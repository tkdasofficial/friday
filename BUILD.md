# BUILD.md — Build, Test & Verification Guide

This manual documents verified build, asset-sync, native C++23 test, Robolectric JVM test, and Android APK packaging commands for FRIDAY.

---

## 1. Verified Environment & Toolchain Versions

| Component | Configured Value (`gradle/libs.versions.toml` / `app/build.gradle.kts`) |
|---|---|
| Android Gradle Plugin | `9.1.1` |
| Gradle Wrapper | `./gradlew` |
| Kotlin | `2.4.21` |
| Java Compatibility | `VERSION_11` |
| Android `compileSdk` / `targetSdk` / `minSdk` | `36` (minor `1`) / `36` / `24` |
| Android NDK | `28.2.13676358` |
| CMake (Android & Native) | `3.31.6` (min `3.22.1` in `native/CMakeLists.txt`) |
| C++ Standard | `C++23` (`-std=c++23 -fexceptions -frtti`) |
| Android STL & ABIs | `c++_shared`, ABIs: `arm64-v8a`, `x86_64` |
| Compose BOM | `2024.09.00` |
| JVM Unit Test Stack | JUnit `4.13.2`, Robolectric `4.16.1` (`@Config(sdk = [36])`) |

**Environment Note:** Never create `local.properties`; `ANDROID_SDK_ROOT` is provided by the environment. Keep `signingConfigs` (`release`, `debugConfig`) in `app/build.gradle.kts` unmodified.

---

## 2. Asset & HBIN Artifact Synchronization

During Android builds, Gradle `preBuild` automatically runs three `Sync` tasks defined in `app/build.gradle.kts`:
- `syncRulesToAssets`: `RULES/` -> `app/src/main/assets/RULES/`
- `syncDatabaseToAssets`: `DATABASE/CONVERSATIONAL/` -> `app/src/main/assets/DATABASE/CONVERSATIONAL/`
- `syncConfigToAssets`: `config/runtime/` -> `app/src/main/assets/config/`

### Recompiling Source Artifacts Before Building

- **Recompile `config/runtime/friday.hbin` from `config/source/friday_config.jsonl`**:
  ```bash
  ./<native_build_dir>/friday_config_cli config/source/friday_config.jsonl config/runtime/friday.hbin
  ```
- **Recompile `DATABASE/CONVERSATIONAL/*.hbin` from `DATABASE/SOURCE_DATA/`**:
  ```bash
  ./<native_build_dir>/dataset_pipeline_cli DATABASE/SOURCE_DATA DATABASE/CONVERSATIONAL
  ```
- **Regenerate/Verify `RULES/*.hbin`**:
  ```bash
  python3 tools/build_rules_hbin.py
  ```

---

## 3. Native C++23 Build & Automated Tests (Host Linux / NDK Clang)

Using Android NDK's C++23 toolchain on Linux (`$ANDROID_HOME` or `/usr/local/lib/android/sdk/ndk/28.2.13676358` clang++) or system C++23 compiler:

```bash
# Configure native library, CLIs, and unit test executables (example using host/NDK C++23 compiler)
cmake -S native -B /tmp/friday_native_build \
  -DCMAKE_BUILD_TYPE=Release

cmake --build /tmp/friday_native_build -j4
```

Run the C++23 test suites (`TMPDIR=/tmp` ensures tests use a writable Linux temp directory):

```bash
TMPDIR=/tmp /tmp/friday_native_build/friday_rules_tests RULES
TMPDIR=/tmp /tmp/friday_native_build/conversational_db_tests DATABASE
TMPDIR=/tmp /tmp/friday_native_build/vocab_db_tests DATABASE
TMPDIR=/tmp /tmp/friday_native_build/config_tests .
TMPDIR=/tmp /tmp/friday_native_build/voice_engine_tests .
```

Or run via CTest:

```bash
TMPDIR=/tmp ctest --test-dir /tmp/friday_native_build --output-on-failure
```

*Note on `voice_engine_tests` on Linux containers*: If `std::filesystem::temp_directory_path()` probes `/data/local/tmp` inside a static NDK-compiled binary when running outside Android, `voice_engine_tests` Test #18 (temp copy) requires `/data/local/tmp` or Android execution; all other suites cleanly use `TMPDIR` or `/tmp`.

Clean temporary build directories after verification:

```bash
rm -rf /tmp/friday_native_build
```

---

## 4. Android Gradle Unit & Robolectric Tests

Run all JVM and Robolectric tests (UI state, permissions, manifest policy checks, asset HBIN header checks, and `filesDir` configuration installation/fallback checks):

```bash
./gradlew :app:testDebugUnitTest
```

Robolectric tests must stay annotated with `@Config(sdk = [36])` because Robolectric `4.16.1` supports up to SDK 36.

---

## 5. Android APK & Native Library Build (`arm64-v8a`, `x86_64`)

### Debug APK Build
```bash
./gradlew :app:assembleDebug
```
Output APK: `app/build/outputs/apk/debug/app-debug.apk`

Inside the APK, verify that native shared libraries (`lib/arm64-v8a/libfriday_core.so`, `lib/arm64-v8a/libc++_shared.so`, `lib/x86_64/libfriday_core.so`, `lib/x86_64/libc++_shared.so`) and assets (`assets/RULES/`, `assets/DATABASE/CONVERSATIONAL/`, `assets/config/friday.hbin`) are packaged.

### Release APK Build (when signing environment variables are set)
```bash
./gradlew :app:assembleRelease
```
Output APK: `app/build/outputs/apk/release/app-release.apk`

---

## 6. Troubleshooting

1. **Missing `assets/config/friday.hbin` or `assets/RULES/`**:
   Run `./gradlew :app:syncConfigToAssets :app:syncRulesToAssets :app:syncDatabaseToAssets` or build `:app:assembleDebug` which triggers `preBuild`.
2. **CMake C++23 compiler errors**:
   Ensure `-std=c++23` is supported by the selected compiler (NDK `28.2.13676358` Clang 19 / Clang 17+ / GCC 13+).
3. **Host test temp-directory failure**:
   Set `TMPDIR=/tmp` when running NDK-compiled static binaries on Linux hosts.
4. **Robolectric SDK exception**:
   Ensure `@Config(sdk = [36])` is present on Robolectric test classes (never `sdk = [37]` with Robolectric `4.16.1`).
5. **Runtime HBIN IntegrityFailure**:
   Do not hand-edit `.hbin` files. Recompile from source via `friday_config_cli`, `dataset_pipeline_cli`, or `tools/build_rules_hbin.py`.
