#include <dlfcn.h>
#include <jni.h>

#include <chrono>
#include <thread>

#include "Core/Seal.hpp"
#include "logging.hpp"

namespace PalSaber::Seal {
namespace {
JavaVM* Vm() {
  void* sl2 = dlopen("libsl2.so", RTLD_NOLOAD | RTLD_NOW);
  auto p = sl2 ? reinterpret_cast<JavaVM**>(dlsym(sl2, "modloader_jvm")) : nullptr;
  return p ? *p : nullptr;
}

struct Attached {
  JavaVM* vm = Vm();
  JNIEnv* env = nullptr;
  bool ours = false;
  Attached() {
    if (!vm || vm->GetEnv((void**)&env, JNI_VERSION_1_6) == JNI_OK) return;
    env = nullptr;
    JavaVMAttachArgs args{JNI_VERSION_1_6, "PalSaberSeal", nullptr};
    if (vm->AttachCurrentThreadAsDaemon(&env, &args) == JNI_OK) ours = true;
    else env = nullptr;
  }
  ~Attached() {
    if (ours) vm->DetachCurrentThread();
  }
  Attached(Attached const&) = delete;
};

struct J {
  JNIEnv* e;
  bool frame, failed, tag = false;
  std::string why;
  explicit J(JNIEnv* env) : e(env), frame(env->PushLocalFrame(48) == 0), failed(!frame) {
    if (!frame) e->ExceptionClear(), why = "Java local frame allocation failed";
  }
  ~J() {
    if (e->ExceptionCheck()) e->ExceptionClear();
    if (frame) e->PopLocalFrame(nullptr);
  }
  J(J const&) = delete;

  bool Bad() {
    if (!e->ExceptionCheck()) return failed;
    jthrowable t = e->ExceptionOccurred();
    e->ExceptionClear();
    if (failed) return true;
    failed = true, why = "a Java exception";
    if (jclass c = e->FindClass("javax/crypto/AEADBadTagException")) tag = t && e->IsInstanceOf(t, c);
    e->ExceptionClear();
    if (jclass c = e->FindClass("java/lang/Object")) {
      jmethodID m = e->GetMethodID(c, "toString", "()Ljava/lang/String;");
      auto s = m && t ? (jstring)e->CallObjectMethod(t, m) : nullptr;
      if (!e->ExceptionCheck() && s)
        if (char const* u = e->GetStringUTFChars(s, nullptr)) why = u, e->ReleaseStringUTFChars(s, u);
    }
    e->ExceptionClear();
    return true;
  }
  template <class T>
  T Ok(T v) {
    if (Bad()) return T{};
    if (!v) failed = true, why = "Java returned null";
    return v;
  }
  jclass Class(char const* n) { return failed ? nullptr : Ok(e->FindClass(n)); }
  jmethodID M(jclass c, char const* n, char const* s) { return failed ? nullptr : Ok(e->GetMethodID(c, n, s)); }
  jmethodID SM(jclass c, char const* n, char const* s) { return failed ? nullptr : Ok(e->GetStaticMethodID(c, n, s)); }
  jstring Str(char const* s) { return failed ? nullptr : Ok(e->NewStringUTF(s)); }
  jbyteArray Bytes_(Bytes const& b) {
    if (failed) return nullptr;
    jbyteArray a = Ok(e->NewByteArray((jsize)b.size()));
    if (a) e->SetByteArrayRegion(a, 0, (jsize)b.size(), (jbyte const*)b.data()), Bad();
    return failed ? nullptr : a;
  }
  bool Read(jobject o, Bytes& out) {
    if (failed || !o) return false;
    auto a = (jbyteArray)o;
    out.assign((size_t)e->GetArrayLength(a), '\0');
    e->GetByteArrayRegion(a, 0, (jsize)out.size(), (jbyte*)out.data());
    return !Bad();
  }
  template <class... A>
  jobject Call(jobject o, jmethodID m, A... a) { return failed ? nullptr : Ok(e->CallObjectMethod(o, m, a...)); }
  template <class... A>
  jobject Static(jclass c, jmethodID m, A... a) { return failed ? nullptr : Ok(e->CallStaticObjectMethod(c, m, a...)); }
  template <class... A>
  jobject New(jclass c, jmethodID m, A... a) { return failed ? nullptr : Ok(e->NewObject(c, m, a...)); }
  template <class... A>
  bool Void(jobject o, jmethodID m, A... a) {
    if (!failed) e->CallVoidMethod(o, m, a...);
    return !Bad();
  }
  Got Result(char const* what) {
    if (!failed) return Got::Ok;
    WARN("Seal: {}: {}", what, why);
    return tag ? Got::Refused : Got::Failed;
  }
};

struct Java final : Backend {
  JNIEnv* env;
  jobject dataKey = nullptr;
  explicit Java(JNIEnv* e) : env(e) {}
  ~Java() override {
    if (dataKey) env->DeleteGlobalRef(dataKey);
  }

  static jobject KeyStore(J& j, jclass ks) {
    jobject store = j.Static(ks, j.SM(ks, "getInstance", "(Ljava/lang/String;)Ljava/security/KeyStore;"), j.Str("AndroidKeyStore"));
    j.Void(store, j.M(ks, "load", "(Ljava/security/KeyStore$LoadStoreParameter;)V"), (jobject) nullptr);
    return j.failed ? nullptr : store;
  }
  static jobject Key(J& j, std::string const& alias, bool& said) {
    said = false;
    jclass ks = j.Class("java/security/KeyStore");
    jobject store = KeyStore(j, ks);
    jmethodID get = j.M(ks, "getKey", "(Ljava/lang/String;[C)Ljava/security/Key;");
    jmethodID has = j.M(ks, "containsAlias", "(Ljava/lang/String;)Z");
    jstring name = j.Str(alias.c_str());
    if (j.failed) return nullptr;
    jobject key = j.e->CallObjectMethod(store, get, name, (jobject) nullptr);
    if (j.Bad() || key) return j.failed ? nullptr : key;
    bool listed = j.e->CallBooleanMethod(store, has, name);
    said = !j.Bad() && !listed;
    return nullptr;
  }
  Look Find(std::string const& alias) override {
    J j(env);
    bool said = false;
    if (Key(j, alias, said)) return Look::There;
    if (j.failed) WARN("Seal: key lookup failed: {}", j.why);
    return said ? Look::Missing : Look::Unsure;
  }
  Got Make(std::string const& alias) override {
    J j(env);
    char const* kB = "Landroid/security/keystore/KeyGenParameterSpec$Builder;";
    jclass bc = j.Class("android/security/keystore/KeyGenParameterSpec$Builder"), sc = j.Class("java/lang/String"), kg = j.Class("javax/crypto/KeyGenerator");
    auto one = [&](char const* s) -> jobjectArray {
      jstring x = j.Str(s);
      return j.failed ? nullptr : j.Ok(j.e->NewObjectArray(1, sc, x));
    };
    auto set = [&](char const* name, char const* arg) { return j.M(bc, name, ("(" + std::string(arg) + ")" + kB).c_str()); };
    jobject b = j.New(bc, j.M(bc, "<init>", "(Ljava/lang/String;I)V"), j.Str(alias.c_str()), (jint)(1 | 2));
    j.Call(b, set("setKeySize", "I"), (jint)256);
    j.Call(b, set("setBlockModes", "[Ljava/lang/String;"), one("GCM"));
    j.Call(b, set("setEncryptionPaddings", "[Ljava/lang/String;"), one("NoPadding"));
    j.Call(b, set("setUserAuthenticationRequired", "Z"), (jint)JNI_FALSE);
    jobject spec = j.Call(b, j.M(bc, "build", "()Landroid/security/keystore/KeyGenParameterSpec;"));
    jobject gen = j.Static(kg, j.SM(kg, "getInstance", "(Ljava/lang/String;Ljava/lang/String;)Ljavax/crypto/KeyGenerator;"), j.Str("AES"), j.Str("AndroidKeyStore"));
    j.Void(gen, j.M(kg, "init", "(Ljava/security/spec/AlgorithmParameterSpec;)V"), spec);
    j.Call(gen, j.M(kg, "generateKey", "()Ljavax/crypto/SecretKey;"));
    return j.Result("key creation");
  }

  static bool Gcm(J& j, bool encrypt, jobject key, Bytes& nonce, Bytes const& ad, Bytes const& in, Bytes& out) {
    jclass cc = j.Class("javax/crypto/Cipher"), gc = j.Class("javax/crypto/spec/GCMParameterSpec");
    jobject c = j.Static(cc, j.SM(cc, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;"), j.Str("AES/GCM/NoPadding"));
    if (encrypt && nonce.empty()) {
      j.Void(c, j.M(cc, "init", "(ILjava/security/Key;)V"), (jint)1, key);
      j.Read(j.Call(c, j.M(cc, "getIV", "()[B")), nonce);
    } else {
      jobject spec = j.New(gc, j.M(gc, "<init>", "(I[B)V"), (jint)128, j.Bytes_(nonce));
      j.Void(c, j.M(cc, "init", "(ILjava/security/Key;Ljava/security/spec/AlgorithmParameterSpec;)V"), (jint)(encrypt ? 1 : 2), key, spec);
    }
    if (!ad.empty()) j.Void(c, j.M(cc, "updateAAD", "([B)V"), j.Bytes_(ad));
    return j.Read(j.Call(c, j.M(cc, "doFinal", "([B)[B"), j.Bytes_(in)), out);
  }
  Got Wrap(std::string const& alias, Bytes const& key, Bytes& iv, Bytes& wrapped) override {
    J j(env);
    bool said;
    iv.clear();
    jobject k = Key(j, alias, said);
    if (!k) return Got::Failed;
    Gcm(j, true, k, iv, "", key, wrapped);
    return j.Result("data key wrapping");
  }
  Got Unwrap(std::string const& alias, Bytes const& iv, Bytes const& wrapped, Bytes& key) override {
    J j(env);
    bool said;
    jobject k = Key(j, alias, said);
    if (!k) return Got::Failed;
    Bytes nonce = iv;
    Gcm(j, false, k, nonce, "", wrapped, key);
    return j.Result("data key unwrapping");
  }
  Got Use(Bytes const& key) override {
    J j(env);
    jclass kc = j.Class("javax/crypto/spec/SecretKeySpec");
    jbyteArray raw = j.Bytes_(key);
    jobject k = j.New(kc, j.M(kc, "<init>", "([BLjava/lang/String;)V"), raw, j.Str("AES"));
    if (raw) {
      Bytes zero(key.size(), '\0');
      j.e->SetByteArrayRegion(raw, 0, (jsize)zero.size(), (jbyte const*)zero.data());
    }
    jobject global = j.failed ? nullptr : j.Ok(env->NewGlobalRef(k));
    if (global) {
      if (dataKey) env->DeleteGlobalRef(dataKey);
      dataKey = global;
    }
    return j.Result("data key import");
  }
  Got Encrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) override {
    if (!dataKey || nonce.empty()) return Got::Failed;
    J j(env);
    Bytes n = nonce;
    Gcm(j, true, dataKey, n, ad, in, out);
    return j.Result("sealing");
  }
  Got Decrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) override {
    if (!dataKey) return Got::Failed;
    J j(env);
    Bytes n = nonce;
    Gcm(j, false, dataKey, n, ad, in, out);
    return j.Result("opening");
  }
  void Pause(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};
}

void WithJava(std::function<void(Backend*)> const& body) {
  Attached at;
  if (!at.env) return body(nullptr);
  Java java(at.env);
  body(&java);
}
}
