using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace MVP05AccessSetup
{
    public sealed class XisoEntry
    {
        public string RelativePath { get; set; }
        public long Offset { get; set; }
        public long Size { get; set; }
    }

    public sealed class XisoValidationResult
    {
        public bool IsValid { get; set; }
        public uint TitleId { get; set; }
        public string TitleName { get; set; }
        public string Error { get; set; }
        public bool IsFolder { get; set; }
        public string SourceRoot { get; set; }
        public long PartitionOffset { get; set; }
        public long TotalBytes { get; set; }
        public int FileCount { get; set; }
    }

    public static class XisoExtractor
    {
        public const uint ExpectedTitleId = 0x45410056u; // MVP Baseball 2005 (USA Xbox)
        private const int SectorSize = 2048;
        private static readonly byte[] XdvdfsMagic = Encoding.ASCII.GetBytes("MICROSOFT*XBOX*MEDIA");
        private static readonly long[] PartitionOffsets = new long[]
        {
            0x0L,        // Plain XISO
            0x18300000L, // Redump XGD1
            0x0FD90000L, // Redump XGD2
            0x02080000L, // Redump XGD3
        };

        public static XisoValidationResult Validate(string path)
        {
            if (string.IsNullOrWhiteSpace(path))
                return Fail("No game file or folder selected.");

            try
            {
                if (Directory.Exists(path))
                    return ValidateFolder(path);
                if (File.Exists(path))
                    return ValidateIso(path);
                return Fail("The selected file or folder does not exist: " + path);
            }
            catch (Exception ex)
            {
                return Fail(ex.Message);
            }
        }

        private static XisoValidationResult Fail(string message)
        {
            return new XisoValidationResult { IsValid = false, Error = message };
        }

        private static bool MatchesMagic(byte[] buf, int offset)
        {
            if (offset + XdvdfsMagic.Length > buf.Length) return false;
            for (int i = 0; i < XdvdfsMagic.Length; i++)
                if (buf[offset + i] != XdvdfsMagic[i]) return false;
            return true;
        }

        private static XisoValidationResult ValidateFolder(string folder)
        {
            string root = folder;
            string xbePath = Path.Combine(root, "default.xbe");
            if (!File.Exists(xbePath))
            {
                string[] subs = Directory.GetDirectories(root);
                var matches = new List<string>();
                foreach (string s in subs)
                    if (File.Exists(Path.Combine(s, "default.xbe")))
                        matches.Add(s);
                if (matches.Count == 1)
                {
                    root = matches[0];
                    xbePath = Path.Combine(root, "default.xbe");
                }
                else
                {
                    return Fail("No default.xbe found directly in the selected folder.");
                }
            }

            byte[] xbeHeader = File.ReadAllBytes(xbePath);
            uint titleId;
            string titleName;
            string err;
            if (!ParseXbeTitle(xbeHeader, out titleId, out titleName, out err))
                return Fail(err);

            if (titleId != ExpectedTitleId)
                return Fail(string.Format("Wrong Xbox game: {0} (Title ID 0x{1:X8}). Expected MVP Baseball 2005 (0x{2:X8}).",
                    string.IsNullOrEmpty(titleName) ? "Unknown" : titleName, titleId, ExpectedTitleId));

            int count = 0;
            long total = 0;
            foreach (string f in Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories))
            {
                count++;
                total += new FileInfo(f).Length;
            }

            return new XisoValidationResult
            {
                IsValid = true,
                IsFolder = true,
                SourceRoot = root,
                TitleId = titleId,
                TitleName = titleName,
                FileCount = count,
                TotalBytes = total,
            };
        }

        private static XisoValidationResult ValidateIso(string isoPath)
        {
            using (var fs = new FileStream(isoPath, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                long partOffset;
                uint rootSector, rootSize;
                if (!FindXdvdfsVolume(fs, out partOffset, out rootSector, out rootSize))
                    return Fail("Not a recognized Xbox XISO or Redump disc image (MICROSOFT*XBOX*MEDIA signature not found).");

                var entries = new List<XisoEntry>();
                var seen = new HashSet<uint>();
                WalkDirectory(fs, partOffset, rootSector, rootSize, "", seen, entries);

                XisoEntry xbe = entries.Find(e => e.RelativePath.Equals("default.xbe", StringComparison.OrdinalIgnoreCase));
                if (xbe == null)
                    return Fail("default.xbe was not found in the Xbox disc image.");

                byte[] xbeBytes = new byte[Math.Min(xbe.Size, 256 * 1024)];
                fs.Seek(xbe.Offset, SeekOrigin.Begin);
                int read = ReadExact(fs, xbeBytes, 0, xbeBytes.Length);
                if (read < 0x124)
                    return Fail("default.xbe header is truncated or unreadable.");

                uint titleId;
                string titleName;
                string err;
                if (!ParseXbeTitle(xbeBytes, out titleId, out titleName, out err))
                    return Fail(err);

                if (titleId != ExpectedTitleId)
                    return Fail(string.Format("Wrong Xbox game: {0} (Title ID 0x{1:X8}). Expected MVP Baseball 2005 (0x{2:X8}).",
                        string.IsNullOrEmpty(titleName) ? "Unknown" : titleName, titleId, ExpectedTitleId));

                long total = 0;
                foreach (var e in entries) total += e.Size;

                return new XisoValidationResult
                {
                    IsValid = true,
                    IsFolder = false,
                    SourceRoot = isoPath,
                    PartitionOffset = partOffset,
                    TitleId = titleId,
                    TitleName = titleName,
                    FileCount = entries.Count,
                    TotalBytes = total,
                };
            }
        }

        private static bool FindXdvdfsVolume(FileStream fs, out long partOffset, out uint rootSector, out uint rootSize)
        {
            byte[] sector = new byte[SectorSize];
            foreach (long baseOff in PartitionOffsets)
            {
                long vd = baseOff + 32L * SectorSize;
                if (vd + SectorSize > fs.Length) continue;
                fs.Seek(vd, SeekOrigin.Begin);
                if (ReadExact(fs, sector, 0, SectorSize) != SectorSize) continue;
                if (MatchesMagic(sector, 0) && MatchesMagic(sector, 0x7EC))
                {
                    partOffset = baseOff;
                    rootSector = BitConverter.ToUInt32(sector, 20);
                    rootSize = BitConverter.ToUInt32(sector, 24);
                    return true;
                }
            }
            partOffset = 0;
            rootSector = 0;
            rootSize = 0;
            return false;
        }

        private static void WalkDirectory(FileStream fs, long partOffset, uint sector, uint size, string prefix,
            HashSet<uint> seen, List<XisoEntry> outEntries)
        {
            if (size == 0 || !seen.Add(sector)) return;
            byte[] table = new byte[size];
            fs.Seek(partOffset + (long)sector * SectorSize, SeekOrigin.Begin);
            if (ReadExact(fs, table, 0, (int)size) != (int)size)
                throw new InvalidDataException("Unexpected end of ISO reading directory table.");

            var stack = new Stack<int>();
            stack.Push(0);
            var visitedOffsets = new HashSet<int>();

            while (stack.Count > 0)
            {
                int o = stack.Pop();
                if (o + 14 > table.Length || !visitedOffsets.Add(o)) continue;

                ushort left = BitConverter.ToUInt16(table, o);
                ushort right = BitConverter.ToUInt16(table, o + 2);
                if (left == 0xFFFF && right == 0xFFFF) continue;

                uint start = BitConverter.ToUInt32(table, o + 4);
                uint length = BitConverter.ToUInt32(table, o + 8);
                byte attr = table[o + 12];
                byte nameLen = table[o + 13];
                if (o + 14 + nameLen > table.Length) continue;

                string name = Encoding.GetEncoding(28591).GetString(table, o + 14, nameLen);
                if (left != 0) stack.Push(left * 4);
                if (right != 0) stack.Push(right * 4);

                string rel = prefix + name;
                if ((attr & 0x10) != 0)
                {
                    WalkDirectory(fs, partOffset, start, length, rel + "/", seen, outEntries);
                }
                else
                {
                    outEntries.Add(new XisoEntry
                    {
                        RelativePath = rel,
                        Offset = partOffset + (long)start * SectorSize,
                        Size = length,
                    });
                }
            }
        }

        private static bool ParseXbeTitle(byte[] xbe, out uint titleId, out string titleName, out string error)
        {
            titleId = 0;
            titleName = "";
            error = null;

            if (xbe == null || xbe.Length < 0x124)
            {
                error = "default.xbe is too small to be a valid Xbox executable.";
                return false;
            }
            if (xbe[0] != 'X' || xbe[1] != 'B' || xbe[2] != 'E' || xbe[3] != 'H')
            {
                error = "default.xbe does not start with the XBEH signature.";
                return false;
            }

            uint baseAddr = BitConverter.ToUInt32(xbe, 0x104);
            uint certAddr = BitConverter.ToUInt32(xbe, 0x118);
            if (certAddr < baseAddr)
            {
                error = "Invalid XBE certificate address.";
                return false;
            }
            long certOff = (long)certAddr - baseAddr;
            if (certOff + 12 + 80 > xbe.Length)
            {
                error = "XBE certificate lies outside the readable header.";
                return false;
            }

            titleId = BitConverter.ToUInt32(xbe, (int)certOff + 8);
            string raw = Encoding.Unicode.GetString(xbe, (int)certOff + 12, 80);
            int nul = raw.IndexOf('\0');
            titleName = nul >= 0 ? raw.Substring(0, nul) : raw;
            return true;
        }

        public static void ExtractToAssets(XisoValidationResult info, string assetsDir, Action<int, string> progress)
        {
            Directory.CreateDirectory(assetsDir);
            if (info.IsFolder)
            {
                var files = new List<string>(Directory.EnumerateFiles(info.SourceRoot, "*", SearchOption.AllDirectories));
                long copied = 0;
                for (int i = 0; i < files.Count; i++)
                {
                    string src = files[i];
                    string rel = src.Substring(info.SourceRoot.Length).TrimStart(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
                    string dst = Path.Combine(assetsDir, rel);
                    Directory.CreateDirectory(Path.GetDirectoryName(dst));
                    File.Copy(src, dst, true);
                    copied += new FileInfo(src).Length;
                    int pct = (int)Math.Min(100, (copied * 100L) / Math.Max(1L, info.TotalBytes));
                    if (progress != null) progress(pct, "Copying " + rel);
                }
                return;
            }

            using (var fs = new FileStream(info.SourceRoot, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                long partOffset;
                uint rootSector, rootSize;
                if (!FindXdvdfsVolume(fs, out partOffset, out rootSector, out rootSize))
                    throw new InvalidDataException("Lost XDVDFS volume header during extraction.");

                var entries = new List<XisoEntry>();
                WalkDirectory(fs, partOffset, rootSector, rootSize, "", new HashSet<uint>(), entries);

                byte[] buf = new byte[1024 * 1024];
                long copied = 0;
                foreach (var e in entries)
                {
                    string dst = Path.Combine(assetsDir, e.RelativePath.Replace('/', Path.DirectorySeparatorChar));
                    Directory.CreateDirectory(Path.GetDirectoryName(dst));
                    string tmp = dst + ".part";
                    fs.Seek(e.Offset, SeekOrigin.Begin);
                    long left = e.Size;
                    using (var outFs = new FileStream(tmp, FileMode.Create, FileAccess.Write, FileShare.None))
                    {
                        while (left > 0)
                        {
                            int want = (int)Math.Min(buf.Length, left);
                            int got = fs.Read(buf, 0, want);
                            if (got <= 0)
                                throw new EndOfStreamException("ISO ended unexpectedly while extracting " + e.RelativePath);
                            outFs.Write(buf, 0, got);
                            left -= got;
                            copied += got;
                        }
                    }
                    if (File.Exists(dst)) File.Delete(dst);
                    File.Move(tmp, dst);
                    int pct = (int)Math.Min(100, (copied * 100L) / Math.Max(1L, info.TotalBytes));
                    if (progress != null) progress(pct, "Extracting " + e.RelativePath);
                }
            }
        }

        private static int ReadExact(Stream s, byte[] buf, int offset, int count)
        {
            int total = 0;
            while (total < count)
            {
                int n = s.Read(buf, offset + total, count - total);
                if (n <= 0) break;
                total += n;
            }
            return total;
        }
    }
}
