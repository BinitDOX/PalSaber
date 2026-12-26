Param([Switch] $clean)
if ($clean -and (Test-Path build)) { Remove-Item build -Recurse }
& cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -B build
if ($LASTEXITCODE -ne 0) { exit 1 }
& cmake --build build
exit $LASTEXITCODE
