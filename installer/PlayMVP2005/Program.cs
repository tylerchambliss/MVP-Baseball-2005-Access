using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

namespace PlayMVP2005
{
    internal static class Program
    {
        [STAThread]
        private static int Main()
        {
            string dir = AppDomain.CurrentDomain.BaseDirectory;
            string gameExe = Path.Combine(dir, "MVP05.exe");
            string xbe = Path.Combine(dir, "assets", "default.xbe");
            string setupExe = Path.Combine(dir, "MVP.2005.Access.Setup.exe");

            if (!File.Exists(gameExe) || !File.Exists(xbe))
            {
                string msg = "MVP Baseball 2005 Access is not completely installed in this folder.\n\n" +
                    "Missing: " + (!File.Exists(gameExe) ? "MVP05.exe " : "") +
                    (!File.Exists(xbe) ? "assets\\default.xbe" : "");
                if (File.Exists(setupExe))
                {
                    var ans = MessageBox.Show(msg + "\n\nWould you like to open Setup now?",
                        "Play MVP Baseball 2005 Access", MessageBoxButtons.YesNo, MessageBoxIcon.Warning);
                    if (ans == DialogResult.Yes)
                        Process.Start(new ProcessStartInfo(setupExe) { WorkingDirectory = dir, UseShellExecute = true });
                }
                else
                {
                    MessageBox.Show(msg + "\n\nRun MVP.2005.Access.Setup.exe with your own USA Xbox ISO to install.",
                        "Play MVP Baseball 2005 Access", MessageBoxButtons.OK, MessageBoxIcon.Error);
                }
                return 1;
            }

            if (!File.Exists(Path.Combine(dir, "prism.dll")))
            {
                MessageBox.Show(
                    "prism.dll was not found beside MVP05.exe. The game will still launch using SAPI5 fallback speech if available.",
                    "Play MVP Baseball 2005 Access", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }

            var psi = new ProcessStartInfo
            {
                FileName = gameExe,
                WorkingDirectory = dir,
                UseShellExecute = true,
            };
            Process.Start(psi);
            return 0;
        }
    }
}
