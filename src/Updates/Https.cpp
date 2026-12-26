#include "Updates/Https.hpp"

#include <dlfcn.h>
#include <jni.h>

#include <vector>

#include "logging.hpp"

namespace PalSaber::Updates {
namespace {
struct Java {
  JavaVM* vm = nullptr;
  JNIEnv* e = nullptr;
  bool ours = false, frame = false, failed = false;
  std::string why;

  Java() {
    void* sl2 = dlopen("libsl2.so", RTLD_NOLOAD | RTLD_NOW);
    auto p = sl2 ? reinterpret_cast<JavaVM**>(dlsym(sl2, "modloader_jvm")) : nullptr;
    vm = p ? *p : nullptr;
    if (!vm) {
      Fail("Java not available");
      return;
    }
    if (vm->GetEnv((void**)&e, JNI_VERSION_1_6) != JNI_OK) {
      e = nullptr;
      JavaVMAttachArgs args{JNI_VERSION_1_6, "PalSaberUpdates", nullptr};
      if (vm->AttachCurrentThreadAsDaemon(&e, &args) != JNI_OK) {
        e = nullptr;
        Fail("Java thread attach failed");
        return;
      }
      ours = true;
    }
    frame = e->PushLocalFrame(64) == 0;
    if (!frame) e->ExceptionClear(), Fail("Java local frame allocation failed");
  }
  ~Java() {
    if (e) {
      if (e->ExceptionCheck()) e->ExceptionClear();
      if (frame) e->PopLocalFrame(nullptr);
    }
    if (ours) vm->DetachCurrentThread();
  }
  Java(Java const&) = delete;

  void Fail(char const* w) {
    if (!failed) failed = true, why = w;
  }
  bool Bad() {
    if (!e || !e->ExceptionCheck()) return failed;
    jthrowable t = e->ExceptionOccurred();
    e->ExceptionClear();
    if (failed) return true;
    failed = true, why = "a Java exception";
    jclass c = t ? e->GetObjectClass(t) : nullptr;
    jclass cc = c ? e->FindClass("java/lang/Class") : nullptr;
    jmethodID m = cc ? e->GetMethodID(cc, "getSimpleName", "()Ljava/lang/String;") : nullptr;
    auto s = m ? (jstring)e->CallObjectMethod(c, m) : nullptr;
    if (!e->ExceptionCheck() && s)
      if (char const* u = e->GetStringUTFChars(s, nullptr)) why = u, e->ReleaseStringUTFChars(s, u);
    e->ExceptionClear();
    return true;
  }
  template <class T>
  T Ok(T v) {
    if (Bad()) return T{};
    if (!v) Fail("Java returned null");
    return v;
  }
  jclass Class(char const* n) { return failed ? nullptr : Ok(e->FindClass(n)); }
  jmethodID M(jclass c, char const* n, char const* s) { return failed ? nullptr : Ok(e->GetMethodID(c, n, s)); }
  jmethodID SM(jclass c, char const* n, char const* s) { return failed ? nullptr : Ok(e->GetStaticMethodID(c, n, s)); }
  jstring Str(std::string const& s) { return failed ? nullptr : Ok(e->NewStringUTF(s.c_str())); }
  jbyteArray Bytes(std::string const& b) {
    jbyteArray a = failed ? nullptr : Ok(e->NewByteArray((jsize)b.size()));
    if (a) e->SetByteArrayRegion(a, 0, (jsize)b.size(), (jbyte const*)b.data()), Bad();
    return failed ? nullptr : a;
  }
  std::string Text(jobject o) {
    std::string out;
    if (failed || !o) return out;
    if (char const* u = e->GetStringUTFChars((jstring)o, nullptr)) out = u, e->ReleaseStringUTFChars((jstring)o, u);
    Bad();
    return out;
  }
  template <class... A>
  jobject Call(jobject o, jmethodID m, A... a) { return failed ? nullptr : Ok(e->CallObjectMethod(o, m, a...)); }
  template <class... A>
  jobject Maybe(jobject o, jmethodID m, A... a) {
    jobject r = failed ? nullptr : e->CallObjectMethod(o, m, a...);
    return Bad() ? nullptr : r;
  }
  template <class... A>
  jobject Static(jclass c, jmethodID m, A... a) { return failed ? nullptr : Ok(e->CallStaticObjectMethod(c, m, a...)); }
  template <class... A>
  jobject New(jclass c, jmethodID m, A... a) { return failed ? nullptr : Ok(e->NewObject(c, m, a...)); }
  template <class... A>
  bool Void(jobject o, jmethodID m, A... a) {
    if (!failed) e->CallVoidMethod(o, m, a...);
    return !Bad();
  }
  template <class... A>
  int Int(jobject o, jmethodID m, A... a) {
    int v = failed ? 0 : e->CallIntMethod(o, m, a...);
    return Bad() ? 0 : v;
  }
};
}

bool HttpsRequest(std::string const& url, Sink const& sink, Reply& r, std::string& why) {
  Java j;
  jclass uc = j.Class("java/net/URL"), cc = j.Class("javax/net/ssl/HttpsURLConnection"), ic = j.Class("java/io/InputStream");
  jobject u = j.New(uc, j.M(uc, "<init>", "(Ljava/lang/String;)V"), j.Str(url));
  jobject c = j.Call(u, j.M(uc, "openConnection", "()Ljava/net/URLConnection;"));
  if (!j.failed && !j.e->IsInstanceOf(c, cc)) j.Fail("not https");
  j.Void(c, j.M(cc, "setInstanceFollowRedirects", "(Z)V"), (jint)JNI_FALSE);
  j.Void(c, j.M(cc, "setUseCaches", "(Z)V"), (jint)JNI_FALSE);
  j.Void(c, j.M(cc, "setConnectTimeout", "(I)V"), (jint)10000);
  j.Void(c, j.M(cc, "setReadTimeout", "(I)V"), (jint)15000);
  jmethodID set = j.M(cc, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V");
  j.Void(c, set, j.Str("User-Agent"), j.Str(kAgent));
  j.Void(c, set, j.Str("Accept-Encoding"), j.Str("identity"));
  jmethodID header = j.M(cc, "getHeaderField", "(Ljava/lang/String;)Ljava/lang/String;"), close = j.M(cc, "disconnect", "()V");
  if (j.failed) return why = j.why, false;
  r.status = j.Int(c, j.M(cc, "getResponseCode", "()I"));
  if (j.failed) {
    r.offline = j.why == "UnknownHostException" || j.why == "ConnectException" || j.why == "NoRouteToHostException";
    return why = j.why, false;
  }
  r.location = j.Text(j.Maybe(c, header, j.Str("Location")));
  std::string length = j.Text(j.Maybe(c, header, j.Str("Content-Length")));
  if (!length.empty() && length.size() < 18 && length.find_first_not_of("0123456789") == std::string::npos) r.length = std::atoll(length.c_str());
  bool ok = !j.failed;
  if (ok && r.status == 200) {
    jobject in = j.Call(c, j.M(cc, "getInputStream", "()Ljava/io/InputStream;"));
    jmethodID read = j.M(ic, "read", "([B)I");
    constexpr jsize kPiece = 65536;
    jbyteArray piece = j.failed ? nullptr : j.Ok(j.e->NewByteArray(kPiece));
    std::vector<char> b(kPiece);
    while (!j.failed) {
      int n = j.Int(in, read, piece);
      if (j.failed || n < 0) break;
      n = std::min(n, (int)kPiece);
      j.e->GetByteArrayRegion(piece, 0, n, (jbyte*)b.data());
      if (j.Bad()) break;
      if (!sink(b.data(), (size_t)n)) {
        ok = false, why = "stopped";
        break;
      }
    }
    if (j.failed) ok = false, why = j.why;
  } else if (!ok) {
    why = j.why;
  }
  if (j.e->ExceptionCheck()) j.e->ExceptionClear();
  j.e->CallVoidMethod(c, close);
  if (j.e->ExceptionCheck()) j.e->ExceptionClear();
  return ok;
}

bool SignedBy(std::string_view key, std::string const& text, std::string const& signature) {
  Java j;
  jclass b64 = j.Class("java/util/Base64"), dec = j.Class("java/util/Base64$Decoder"), spec = j.Class("java/security/spec/X509EncodedKeySpec"),
         kf = j.Class("java/security/KeyFactory"), sc = j.Class("java/security/Signature");
  jobject d = j.Static(b64, j.SM(b64, "getMimeDecoder", "()Ljava/util/Base64$Decoder;"));
  jmethodID decode = j.M(dec, "decode", "(Ljava/lang/String;)[B");
  jobject k = j.New(spec, j.M(spec, "<init>", "([B)V"), j.Call(d, decode, j.Str(std::string(key))));
  jobject f = j.Static(kf, j.SM(kf, "getInstance", "(Ljava/lang/String;)Ljava/security/KeyFactory;"), j.Str("EC"));
  jobject pub = j.Call(f, j.M(kf, "generatePublic", "(Ljava/security/spec/KeySpec;)Ljava/security/PublicKey;"), k);
  jobject s = j.Static(sc, j.SM(sc, "getInstance", "(Ljava/lang/String;)Ljava/security/Signature;"), j.Str("SHA256withECDSA"));
  j.Void(s, j.M(sc, "initVerify", "(Ljava/security/PublicKey;)V"), pub);
  j.Void(s, j.M(sc, "update", "([B)V"), j.Bytes(text));
  jobject sig = j.Call(d, decode, j.Str(signature));
  jmethodID verify = j.M(sc, "verify", "([B)Z");
  if (j.failed) return WARN("Updates: signature could not be checked: {}", j.why), false;
  bool good = j.e->CallBooleanMethod(s, verify, sig);
  return !j.Bad() && good;
}
}
