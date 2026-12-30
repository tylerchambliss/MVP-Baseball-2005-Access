using System;
using System.IO;
using System.Windows.Forms;

namespace MVP05AccessSetup
{
    internal static class Program
    {
        [STAThread]
        private static int Main(string[] args)
        {
            if (args.Length >= 2 && string.Equals(args[0], "--verify-iso", StringComparison.OrdinalIgnoreCase))
            {
                var res = XisoExtractor.Validate(args[1]);
                if (res.IsValid)
                {
                    Console.WriteLine("VALID: {0} (Title ID 0x{1:X8}), {2} files, {3:F1} MB, partition offset 0x{4:X}",
                        res.TitleName, res.TitleId, res.FileCount, res.TotalBytes / (1024.0 * 1024.0), res.PartitionOffset);
                    return 0;
                }
                Console.Error.WriteLine("INVALID: " + res.Error);
                return 1;
            }

            if (args.Length >= 3 && string.Equals(args[0], "--install", StringComparison.OrdinalIgnoreCase))
            {
                string source = args[1];
                string dest = args[2];
                string installerDir = AppDomain.CurrentDomain.BaseDirectory;
                try
                {
                    Console.WriteLine("Checking game image...");
                    var info = XisoExtractor.Validate(source);
                    if (!info.IsValid)
                    {
                        Console.Error.WriteLine("ERROR: " + info.Error);
                        return 1;
                    }
                    Console.WriteLine("Verified {0} (Title ID 0x{1:X8}, {2} files).",
                        info.TitleName, info.TitleId, info.FileCount);

                    Directory.CreateDirectory(dest);
                    string assetsDir = Path.Combine(dest, "assets");
                    int lastLogged = -1;
                    XisoExtractor.ExtractToAssets(info, assetsDir, (pct, msg) =>
                    {
                        if (pct >= lastLogged + 20 || pct == 100)
                        {
                            lastLogged = pct;
                            Console.WriteLine("Extracting ({0}%): {1}", pct, msg);
                        }
                    });

                    Console.WriteLine("Copying accessibility runtime and guides...");
                    LocalBuilder.CopyRuntimePayload(installerDir, dest, Console.WriteLine);

                    Console.WriteLine("Checking local build...");
                    bool ok = LocalBuilder.BuildLocally(installerDir, dest, Console.WriteLine, null);
                    if (!ok)
                    {
                        Console.Error.WriteLine("ERROR: Local build failed.");
                        return 1;
                    }

                    Console.WriteLine("Installation complete!");
                    return 0;
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine("ERROR: " + ex.Message);
                    return 1;
                }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
            return 0;
        }
    }
}
