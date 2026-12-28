using System;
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

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
            return 0;
        }
    }
}
