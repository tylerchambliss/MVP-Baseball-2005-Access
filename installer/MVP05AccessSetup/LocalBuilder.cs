using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace MVP05AccessSetup
{
    public static class LocalBuilder
    {
        public static bool HasPrebuiltSourceTree(string destDir)
        {
            return File.Exists(Path.Combine(destDir, "CMakeLists.txt")) &&
                   File.Exists(Path.Combine(destDir, "Build-Source.cmd"));
        }

        public static bool HasPortableToolchain(string installerDir)
        {
            return File.Exists(Path.Combine(installerDir, "tools", "xbe_recomp.exe")) &&
                   File.Exists(Path.Combine(installerDir, "config", "game.toml")) &&
                   Directory.Exists(Path.Combine(installerDir, "sdk", "xdk")) &&
                   File.Exists(Path.Combine(installerDir, "prebuilt", "libmvp05_host.a")) &&
                   File.Exists(Path.Combine(installerDir, "prebuilt", "libSDL3.a")) &&
                   File.Exists(Path.Combine(installerDir, "toolchain", "bin", "x86_64-w64-mingw32-clang++.exe")) &&
                   File.Exists(Path.Combine(installerDir, "sdk", "runtime", "cpu", "x86_ops.h"));
        }

        public static string FindVisualStudioVcVars()
        {
            string[] candidates = new string[]
            {
                @"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
                @"C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
                @"C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
                @"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
            };
            foreach (string c in candidates)
                if (File.Exists(c)) return c;
            return null;
        }

        public static string FindLlvmBin(string installerDir)
        {
            string bundled = Path.Combine(installerDir, "toolchain", "bin");
            if (File.Exists(Path.Combine(bundled, "clang++.exe"))) return bundled;

            string bundledLegacy = Path.Combine(installerDir, "compiler", "bin");
            if (File.Exists(Path.Combine(bundledLegacy, "clang++.exe"))) return bundledLegacy;

            string sysLlvm = @"C:\Program Files\LLVM\bin";
            if (File.Exists(Path.Combine(sysLlvm, "clang++.exe"))) return sysLlvm;

            string vsLlvm = @"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin";
            if (File.Exists(Path.Combine(vsLlvm, "clang++.exe"))) return vsLlvm;

            return null;
        }

        public static void CopyRuntimePayload(string payloadDir, string destDir, Action<string> log)
        {
            if (!Directory.Exists(payloadDir)) return;

            string[] files = new string[]
            {
                "prism.dll",
                "d3dcompiler_ms.dll",
                "Play MVP 2005.exe",
                "mvp05-settings.toml",
                "LICENSE",
                "THIRD_PARTY.txt",
                "SDK-LICENSE.txt",
                "PRISM-NOTICE.txt",
                "MICROSOFT-RUNTIME-NOTICE.txt",
                "LLVM-MINGW-LICENSE.txt",
            };
            foreach (string name in files)
            {
                string src = Path.Combine(payloadDir, name);
                if (File.Exists(src))
                {
                    string dst = Path.Combine(destDir, name);
                    if (name == "mvp05-settings.toml" && File.Exists(dst)) continue;
                    File.Copy(src, dst, true);
                    if (log != null) log("Copied " + name);
                }
            }

            string guidesSrc = Path.Combine(payloadDir, "Guides");
            if (Directory.Exists(guidesSrc))
            {
                CopyDirectory(guidesSrc, Path.Combine(destDir, "Guides"));
                if (log != null) log("Installed Accessibility Guides.");
            }
        }

        public static bool BuildLocally(string installerDir, string destDir, Action<string> log, Action<int> setProgress = null)
        {
            string xbe = Path.Combine(destDir, "assets", "default.xbe");
            if (!File.Exists(xbe))
            {
                if (log != null) log("ERROR: assets\\default.xbe not found.");
                return false;
            }

            // Mode 1: Self-contained portable local build (no Visual Studio / LLVM / CMake required!)
            if (HasPortableToolchain(installerDir))
            {
                return BuildWithPortableToolchain(installerDir, destDir, xbe, log, setProgress);
            }

            // Mode 2: Developer source-tree build (CMake + Clang + Ninja)
            string buildCmd = Path.Combine(destDir, "Build-Source.cmd");
            if (File.Exists(buildCmd))
            {
                if (log != null) log("Starting local native build from source tree...");
                string vcvars = FindVisualStudioVcVars();
                string llvm = FindLlvmBin(installerDir);
                string cmakeBin = @"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin";

                var sb = new StringBuilder();
                if (!string.IsNullOrEmpty(vcvars))
                    sb.AppendFormat("call \"{0}\" && ", vcvars);
                if (!string.IsNullOrEmpty(llvm))
                    sb.AppendFormat("set \"PATH={0};%PATH%\" && ", llvm);
                if (Directory.Exists(cmakeBin))
                    sb.AppendFormat("set \"PATH={0};%PATH%\" && ", cmakeBin);
                sb.AppendFormat("set \"MVP_NO_PAUSE=1\" && cd /d \"{0}\" && cmake --preset release && cmake --build --preset release --target MVP05", destDir);

                int rc = RunProcess("cmd.exe", "/c \"" + sb.ToString() + "\"", destDir, null, log);
                if (rc != 0) return false;
                string builtExe = Path.Combine(destDir, "out", "build", "release", "MVP05.exe");
                if (File.Exists(builtExe))
                    File.Copy(builtExe, Path.Combine(destDir, "MVP05.exe"), true);
                string builtD3dc = Path.Combine(destDir, "out", "build", "release", "d3dcompiler_ms.dll");
                if (File.Exists(builtD3dc))
                    File.Copy(builtD3dc, Path.Combine(destDir, "d3dcompiler_ms.dll"), true);
                return File.Exists(Path.Combine(destDir, "MVP05.exe"));
            }

            if (log != null)
                log("ERROR: Portable build toolchain files are missing from the installer folder. Re-extract the full release ZIP and run Setup from inside it.");
            return false;
        }

        private static bool BuildWithPortableToolchain(string installerDir, string destDir, string xbe, Action<string> log, Action<int> setProgress)
        {
            string recompExe = Path.Combine(installerDir, "tools", "xbe_recomp.exe");
            string cfgPath = Path.Combine(installerDir, "config", "game.toml");
            string xdkDir = Path.Combine(installerDir, "sdk", "xdk");
            string hostLib = Path.Combine(installerDir, "prebuilt", "libmvp05_host.a");
            string sdlLib = Path.Combine(installerDir, "prebuilt", "libSDL3.a");
            string tcBin = Path.Combine(installerDir, "toolchain", "bin");
            string clangExe = Path.Combine(tcBin, "x86_64-w64-mingw32-clang++.exe");
            string runtimeInc = Path.Combine(installerDir, "sdk", "runtime");

            string winSys = Environment.GetFolderPath(Environment.SpecialFolder.System);
            string winDir = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
            string childPath = tcBin + ";" + winSys + ";" + winDir;

            string tmpDir = Path.Combine(destDir, "_build_tmp");
            string genDir = Path.Combine(tmpDir, "generated", "game");
            string objDir = Path.Combine(tmpDir, "obj");

            try
            {
                if (Directory.Exists(tmpDir))
                    Directory.Delete(tmpDir, true);
                Directory.CreateDirectory(genDir);
                Directory.CreateDirectory(objDir);
            }
            catch (Exception ex)
            {
                if (log != null) log("ERROR: Could not prepare temporary build folder: " + ex.Message);
                return false;
            }

            // Step 1a: Recompile user's local default.xbe -> C++ source
            if (setProgress != null) setProgress(47);
            if (log != null) log("Running xbe_recomp on your local default.xbe...");
            string recompArgs = string.Format("\"{0}\" \"{1}\" \"{2}\" --xdk \"{3}\"", cfgPath, xbe, genDir, xdkDir);
            int rc = RunProcess(recompExe, recompArgs, tmpDir, childPath, log);
            if (rc != 0)
            {
                if (log != null) log("ERROR: xbe_recomp exited with code " + rc);
                return false;
            }

            // Step 1b: Write kImageSha1 from user's extracted default.xbe
            string sha1Hex;
            using (var sha1 = SHA1.Create())
            using (var fs = File.OpenRead(xbe))
            {
                byte[] hash = sha1.ComputeHash(fs);
                var hsb = new StringBuilder(hash.Length * 2);
                foreach (byte b in hash) hsb.Append(b.ToString("x2"));
                sha1Hex = hsb.ToString();
            }
            string xbeHashCpp = Path.Combine(genDir, "MVP05_xbe.cpp");
            File.WriteAllText(xbeHashCpp, "extern const char kImageSha1[] = \"" + sha1Hex + "\";\n");

            // Step 1c: Compile all generated C++ files in parallel
            string[] cpps = Directory.GetFiles(genDir, "*.cpp").OrderBy(p => p, StringComparer.OrdinalIgnoreCase).ToArray();
            if (cpps.Length == 0)
            {
                if (log != null) log("ERROR: xbe_recomp produced no C++ files.");
                return false;
            }

            int maxWorkers = Math.Max(1, Math.Min(Environment.ProcessorCount, 8));
            if (log != null) log(string.Format("Compiling {0} game code modules using {1} threads (this usually takes 1-2 minutes)...", cpps.Length, maxWorkers));
            if (setProgress != null) setProgress(50);

            int completed = 0;
            int failed = 0;
            var objFiles = new ConcurrentBag<string>();
            var firstError = new ConcurrentQueue<string>();

            var po = new ParallelOptions { MaxDegreeOfParallelism = maxWorkers };
            Parallel.ForEach(cpps, po, (cpp, state) =>
            {
                if (Volatile.Read(ref failed) != 0)
                {
                    state.Stop();
                    return;
                }

                string obj = Path.Combine(objDir, Path.GetFileName(cpp) + ".o");
                string args = string.Format(
                    "-c -march=x86-64-v2 -O2 -DNDEBUG -std=gnu++20 -fno-strict-aliasing " +
                    "-Wno-unused-label -Wno-parentheses-equality -Wno-unused-variable " +
                    "-I\"{0}\" -I\"{1}\" -o \"{2}\" \"{3}\"",
                    runtimeInc, genDir, obj, cpp);

                var errBuf = new StringBuilder();
                int crc = RunProcess(clangExe, args, tmpDir, childPath, line =>
                {
                    lock (errBuf)
                    {
                        if (errBuf.Length < 4000)
                            errBuf.AppendLine(line);
                    }
                });

                if (crc != 0)
                {
                    Interlocked.Exchange(ref failed, 1);
                    firstError.Enqueue(Path.GetFileName(cpp) + ": " + errBuf.ToString().Trim());
                    state.Stop();
                    return;
                }

                objFiles.Add(obj);
                int done = Interlocked.Increment(ref completed);
                int pct = 50 + (done * 42) / cpps.Length;
                if (setProgress != null) setProgress(pct);
                if (done % 15 == 0 || done == cpps.Length)
                {
                    if (log != null) log(string.Format("Compiled {0}/{1} modules...", done, cpps.Length));
                }
            });

            if (failed != 0)
            {
                string errMsg;
                if (firstError.TryDequeue(out errMsg) && log != null)
                    log("ERROR compiling " + errMsg);
                return false;
            }

            // Step 1d: Link MVP05.exe via response file
            if (setProgress != null) setProgress(93);
            if (log != null) log("Linking MVP05.exe...");

            string outExe = Path.Combine(destDir, "MVP05.exe");
            string rspPath = Path.Combine(tmpDir, "link.rsp");
            var rsp = new StringBuilder();
            foreach (string o in objFiles.OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
                rsp.AppendLine(QuoteRsp(o));
            rsp.AppendLine("-Wl,--whole-archive");
            rsp.AppendLine(QuoteRsp(hostLib));
            rsp.AppendLine("-Wl,--no-whole-archive");
            rsp.AppendLine(QuoteRsp(sdlLib));
            rsp.AppendLine("-mwindows");
            rsp.AppendLine("-municode");
            rsp.AppendLine("-fuse-ld=lld");
            rsp.AppendLine("-static");
            rsp.AppendLine("-ld3d12 -ldxgi -ldxguid -ld3dcompiler -lxaudio2_8 -lsapi");
            rsp.AppendLine("-lole32 -lwindowscodecs -ldbghelp -lwinmm -ldwmapi -lws2_32");
            rsp.AppendLine("-lkernel32 -luser32 -lgdi32 -limm32 -loleaut32 -lversion");
            rsp.AppendLine("-luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -lcomdlg32 -lwinspool");
            rsp.AppendLine("-o");
            rsp.AppendLine(QuoteRsp(outExe));
            File.WriteAllText(rspPath, rsp.ToString());

            int lrc = RunProcess(clangExe, "@\"" + rspPath + "\"", tmpDir, childPath, log);
            if (lrc != 0)
            {
                if (log != null) log("ERROR: Linker exited with code " + lrc);
                return false;
            }

            // Step 1e: Verify MVP05.exe and clean up temp directory
            if (!File.Exists(outExe) || new FileInfo(outExe).Length < 1024 * 1024)
            {
                if (log != null) log("ERROR: MVP05.exe was not produced cleanly.");
                return false;
            }

            try
            {
                Directory.Delete(tmpDir, true);
            }
            catch
            {
                // Non-fatal: temp directory cleanup failed (e.g., AV scan lock)
            }

            if (setProgress != null) setProgress(99);
            if (log != null) log(string.Format("Built MVP05.exe ({0:F1} MB).", new FileInfo(outExe).Length / (1024.0 * 1024.0)));
            return true;
        }

        private static string QuoteRsp(string path)
        {
            return "\"" + path.Replace('\\', '/') + "\"";
        }

        private static int RunProcess(string fileName, string args, string workDir, string overridePath, Action<string> log)
        {
            var psi = new ProcessStartInfo
            {
                FileName = fileName,
                Arguments = args,
                WorkingDirectory = workDir,
                UseShellExecute = false,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                CreateNoWindow = true,
            };
            if (!string.IsNullOrEmpty(overridePath))
                psi.EnvironmentVariables["PATH"] = overridePath;

            using (var proc = Process.Start(psi))
            {
                proc.OutputDataReceived += (s, e) => { if (!string.IsNullOrEmpty(e.Data) && log != null) log(e.Data); };
                proc.ErrorDataReceived += (s, e) => { if (!string.IsNullOrEmpty(e.Data) && log != null) log(e.Data); };
                proc.BeginOutputReadLine();
                proc.BeginErrorReadLine();
                proc.WaitForExit();
                return proc.ExitCode;
            }
        }

        private static void CopyDirectory(string srcDir, string dstDir)
        {
            Directory.CreateDirectory(dstDir);
            foreach (string f in Directory.GetFiles(srcDir))
                File.Copy(f, Path.Combine(dstDir, Path.GetFileName(f)), true);
            foreach (string d in Directory.GetDirectories(srcDir))
                CopyDirectory(d, Path.Combine(dstDir, Path.GetFileName(d)));
        }
    }
}
