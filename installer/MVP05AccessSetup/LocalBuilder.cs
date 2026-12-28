using System;
using System.Diagnostics;
using System.IO;
using System.Text;

namespace MVP05AccessSetup
{
    public static class LocalBuilder
    {
        public static bool HasPrebuiltSourceTree(string destDir)
        {
            return File.Exists(Path.Combine(destDir, "CMakeLists.txt")) &&
                   File.Exists(Path.Combine(destDir, "Build-Source.cmd"));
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
            string bundled = Path.Combine(installerDir, "compiler", "bin");
            if (File.Exists(Path.Combine(bundled, "clang++.exe"))) return bundled;

            string sysLlvm = @"C:\Program Files\LLVM\bin";
            if (File.Exists(Path.Combine(sysLlvm, "clang++.exe"))) return sysLlvm;

            string vsLlvm = @"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin";
            if (File.Exists(Path.Combine(vsLlvm, "clang++.exe"))) return vsLlvm;

            return null;
        }

        public static void CopyRuntimePayload(string payloadDir, string destDir, Action<string> log)
        {
            if (!Directory.Exists(payloadDir)) return;

            string[] files = new string[] { "prism.dll", "Play MVP 2005.exe", "mvp05-settings.toml", "LICENSE", "THIRD_PARTY.txt", "SDK-LICENSE.txt" };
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

        public static bool BuildLocally(string installerDir, string destDir, Action<string> log)
        {
            string xbe = Path.Combine(destDir, "assets", "default.xbe");
            if (!File.Exists(xbe))
            {
                if (log != null) log("ERROR: assets\\default.xbe not found.");
                return false;
            }

            // Mode 1: Source-based local build (CMake + Clang + Ninja)
            string buildCmd = Path.Combine(destDir, "Build-Source.cmd");
            if (File.Exists(buildCmd))
            {
                if (log != null) log("Starting local native build from extracted Xbox files...");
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

                int rc = RunProcess("cmd.exe", "/c \"" + sb.ToString() + "\"", destDir, log);
                if (rc != 0) return false;
                string builtExe = Path.Combine(destDir, "out", "build", "release", "MVP05.exe");
                if (File.Exists(builtExe))
                    File.Copy(builtExe, Path.Combine(destDir, "MVP05.exe"), true);
                string builtD3dc = Path.Combine(destDir, "out", "build", "release", "d3dcompiler_ms.dll");
                if (File.Exists(builtD3dc))
                    File.Copy(builtD3dc, Path.Combine(destDir, "d3dcompiler_ms.dll"), true);
                return true;
            }

            // Mode 2: Prebuilt xbe_recomp payload missing
            string recompExe = Path.Combine(installerDir, "tools", "xbe_recomp.exe");
            if (File.Exists(recompExe))
            {
                if (log != null) log("Running xbe_recomp on your local default.xbe...");
                int rc = RunProcess(recompExe, "config\\game.toml --xdk sdk\\xdk", destDir, log);
                if (rc != 0)
                {
                    if (log != null) log("ERROR: xbe_recomp exited with code " + rc);
                    return false;
                }
                if (log != null) log("Recompilation step complete.");
                return true;
            }

            if (log != null) log("Assets extracted and verified successfully. Copy MVP05.exe or source build files into the destination folder to finish building.");
            return true;
        }

        private static int RunProcess(string fileName, string args, string workDir, Action<string> log)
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
