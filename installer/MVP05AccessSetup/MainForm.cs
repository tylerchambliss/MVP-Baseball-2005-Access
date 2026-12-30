using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace MVP05AccessSetup
{
    public sealed class MainForm : Form
    {
        private readonly TextBox _txtSource;
        private readonly TextBox _txtDest;
        private readonly TextBox _txtStatus;
        private readonly ProgressBar _progress;
        private readonly Button _btnBrowseIso;
        private readonly Button _btnBrowseFolder;
        private readonly Button _btnBrowseDest;
        private readonly Button _btnInstall;
        private readonly Button _btnReleaseNotes;
        private readonly Button _btnGuide;
        private readonly Button _btnClose;

        private bool _busy = false;
        private readonly string _installerDir = AppDomain.CurrentDomain.BaseDirectory;

        public MainForm()
        {
            Text = "MVP Baseball 2005 Access Setup";
            StartPosition = FormStartPosition.CenterScreen;
            Size = new Size(680, 520);
            MinimumSize = new Size(600, 440);
            AccessibleName = "MVP Baseball 2005 Access Setup";
            AccessibleDescription = "Installs MVP Baseball 2005 Access using your own legally acquired USA Xbox disc image.";

            var lblIntro = new Label
            {
                Text = "Select your own USA Original Xbox MVP Baseball 2005 (.iso) or extracted game folder. No game ROMs or copyrighted assets are included with this installer.",
                Location = new Point(16, 14),
                Size = new Size(632, 36),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
            };

            var lblSource = new Label
            {
                Text = "&Game file or folder:",
                Location = new Point(16, 62),
                AutoSize = true,
            };
            _txtSource = new TextBox
            {
                Location = new Point(16, 84),
                Size = new Size(432, 24),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                AccessibleName = "Game file or folder path",
                TabIndex = 1,
            };
            _btnBrowseIso = new Button
            {
                Text = "&Browse ISO...",
                Location = new Point(456, 82),
                Size = new Size(96, 28),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                AccessibleName = "Browse for Xbox ISO file",
                TabIndex = 2,
            };
            _btnBrowseFolder = new Button
            {
                Text = "&Folder...",
                Location = new Point(556, 82),
                Size = new Size(92, 28),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                AccessibleName = "Browse for extracted Xbox game folder",
                TabIndex = 3,
            };

            var lblDest = new Label
            {
                Text = "Desti&nation folder:",
                Location = new Point(16, 122),
                AutoSize = true,
            };
            _txtDest = new TextBox
            {
                Text = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "MVP Baseball 2005 Access"),
                Location = new Point(16, 144),
                Size = new Size(536, 24),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                AccessibleName = "Destination folder path",
                TabIndex = 4,
            };
            _btnBrowseDest = new Button
            {
                Text = "C&hange...",
                Location = new Point(556, 142),
                Size = new Size(92, 28),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                AccessibleName = "Change destination folder",
                TabIndex = 5,
            };

            _btnInstall = new Button
            {
                Text = "&Install and Build",
                Location = new Point(16, 186),
                Size = new Size(150, 34),
                AccessibleName = "Install and build MVP Baseball 2005 Access",
                TabIndex = 6,
            };
            _btnReleaseNotes = new Button
            {
                Text = "&Release Notes",
                Location = new Point(176, 186),
                Size = new Size(130, 34),
                TabIndex = 7,
            };
            _btnGuide = new Button
            {
                Text = "&Open Guide",
                Location = new Point(316, 186),
                Size = new Size(120, 34),
                TabIndex = 8,
            };
            _btnClose = new Button
            {
                Text = "Close",
                Location = new Point(556, 186),
                Size = new Size(92, 34),
                Anchor = AnchorStyles.Top | AnchorStyles.Right,
                TabIndex = 9,
            };

            _progress = new ProgressBar
            {
                Location = new Point(16, 232),
                Size = new Size(632, 22),
                Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right,
                Minimum = 0,
                Maximum = 100,
                AccessibleName = "Installation progress",
            };

            var lblStatus = new Label
            {
                Text = "&Status:",
                Location = new Point(16, 264),
                AutoSize = true,
            };
            _txtStatus = new TextBox
            {
                Location = new Point(16, 286),
                Size = new Size(632, 174),
                Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right,
                Multiline = true,
                ReadOnly = true,
                ScrollBars = ScrollBars.Vertical,
                AccessibleName = "Installation status log",
                Text = "Ready. Press Alt+B to select your USA Xbox MVP Baseball 2005 ISO, then press Alt+I to install." + Environment.NewLine,
                TabIndex = 10,
            };

            Controls.AddRange(new Control[]
            {
                lblIntro, lblSource, _txtSource, _btnBrowseIso, _btnBrowseFolder,
                lblDest, _txtDest, _btnBrowseDest,
                _btnInstall, _btnReleaseNotes, _btnGuide, _btnClose,
                _progress, lblStatus, _txtStatus
            });

            _btnBrowseIso.Click += OnBrowseIso;
            _btnBrowseFolder.Click += OnBrowseFolder;
            _btnBrowseDest.Click += OnBrowseDest;
            _btnInstall.Click += OnInstallClick;
            _btnReleaseNotes.Click += OnReleaseNotesClick;
            _btnGuide.Click += OnGuideClick;
            _btnClose.Click += (s, e) => Close();
        }

        private void AppendStatus(string line)
        {
            if (InvokeRequired)
            {
                BeginInvoke(new Action<string>(AppendStatus), line);
                return;
            }
            _txtStatus.AppendText(line + Environment.NewLine);
        }

        private void SetProgress(int pct)
        {
            if (InvokeRequired)
            {
                BeginInvoke(new Action<int>(SetProgress), pct);
                return;
            }
            _progress.Value = Math.Max(0, Math.Min(100, pct));
        }

        private void OnBrowseIso(object sender, EventArgs e)
        {
            using (var dlg = new OpenFileDialog())
            {
                dlg.Title = "Select USA Xbox MVP Baseball 2005 ISO";
                dlg.Filter = "Xbox Disc Images (*.iso;*.xiso)|*.iso;*.xiso|All files (*.*)|*.*";
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    _txtSource.Text = dlg.FileName;
                    var check = XisoExtractor.Validate(dlg.FileName);
                    if (check.IsValid)
                        AppendStatus(string.Format("Verified: {0} (0x{1:X8}), {2} files, {3:F1} MB.",
                            check.TitleName, check.TitleId, check.FileCount, check.TotalBytes / (1024.0 * 1024.0)));
                    else
                        AppendStatus("Validation failed: " + check.Error);
                }
            }
        }

        private void OnBrowseFolder(object sender, EventArgs e)
        {
            using (var dlg = new FolderBrowserDialog())
            {
                dlg.Description = "Select the extracted Xbox game folder containing default.xbe.";
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    _txtSource.Text = dlg.SelectedPath;
                    var check = XisoExtractor.Validate(dlg.SelectedPath);
                    if (check.IsValid)
                        AppendStatus(string.Format("Verified folder: {0} (0x{1:X8}), {2} files.",
                            check.TitleName, check.TitleId, check.FileCount));
                    else
                        AppendStatus("Validation failed: " + check.Error);
                }
            }
        }

        private void OnBrowseDest(object sender, EventArgs e)
        {
            using (var dlg = new FolderBrowserDialog())
            {
                dlg.Description = "Choose the destination folder for MVP Baseball 2005 Access.";
                dlg.SelectedPath = _txtDest.Text;
                if (dlg.ShowDialog(this) == DialogResult.OK)
                    _txtDest.Text = dlg.SelectedPath;
            }
        }

        private void OnReleaseNotesClick(object sender, EventArgs e)
        {
            string notes = "MVP Baseball 2005 Access v1.0.2\r\n\r\n" +
                "- Self-contained local builder: works on fresh Windows 10/11 PCs with no Visual Studio, CMake, or LLVM needed.\r\n" +
                "- Fixed xbe_recomp path resolution for custom install folders (including folders with spaces).\r\n" +
                "- Copies d3dcompiler_ms.dll and required runtime/license notices alongside MVP05.exe.\r\n" +
                "- Includes all v1.0.1 batting aim, lock-on chime, 9-zone strike callout, stamina TTS, and name fixes.\r\n";
            MessageBox.Show(this, notes, "Release Notes", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private void OnGuideClick(object sender, EventArgs e)
        {
            string[] candidates = new string[]
            {
                Path.Combine(_txtDest.Text, "Guides", "Accessibility_Guide.html"),
                Path.Combine(_installerDir, "Guides", "Accessibility_Guide.html"),
                Path.Combine(_installerDir, "guides", "Accessibility_Guide.html"),
            };
            foreach (string c in candidates)
            {
                if (File.Exists(c))
                {
                    Process.Start(new ProcessStartInfo(c) { UseShellExecute = true });
                    return;
                }
            }
            MessageBox.Show(this, "Accessibility Guide not found yet.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        private async void OnInstallClick(object sender, EventArgs e)
        {
            if (_busy) return;
            string source = _txtSource.Text.Trim();
            string dest = _txtDest.Text.Trim();
            if (string.IsNullOrEmpty(source) || string.IsNullOrEmpty(dest))
            {
                MessageBox.Show(this, "Please select both your game ISO/folder and a destination folder.", Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            _busy = true;
            _btnInstall.Enabled = false;
            SetProgress(0);

            try
            {
                await Task.Run(() =>
                {
                    AppendStatus("Checking game image...");
                    var info = XisoExtractor.Validate(source);
                    if (!info.IsValid)
                        throw new InvalidOperationException(info.Error);

                    AppendStatus(string.Format("Verified {0} (Title ID 0x{1:X8}, {2} files).",
                        info.TitleName, info.TitleId, info.FileCount));

                    Directory.CreateDirectory(dest);
                    string assetsDir = Path.Combine(dest, "assets");
                    int lastLogged = -1;
                    XisoExtractor.ExtractToAssets(info, assetsDir, (pct, msg) =>
                    {
                        SetProgress((pct * 45) / 100);
                        if (pct >= lastLogged + 20 || pct == 100)
                        {
                            lastLogged = pct;
                            AppendStatus(string.Format("Extracting ({0}%): {1}", pct, msg));
                        }
                    });

                    AppendStatus("Copying accessibility runtime and guides...");
                    LocalBuilder.CopyRuntimePayload(_installerDir, dest, AppendStatus);
                    SetProgress(46);

                    AppendStatus("Checking local build...");
                    bool ok = LocalBuilder.BuildLocally(_installerDir, dest, AppendStatus, SetProgress);
                    if (!ok)
                        throw new InvalidOperationException("Local build failed. See status log above for details.");

                    SetProgress(100);
                    AppendStatus("Installation complete!");
                });

                var open = MessageBox.Show(this,
                    "MVP Baseball 2005 Access is ready.\n\nWould you like to open the Accessibility Guide now?",
                    Text, MessageBoxButtons.YesNo, MessageBoxIcon.Information);
                if (open == DialogResult.Yes)
                    OnGuideClick(this, EventArgs.Empty);
            }
            catch (Exception ex)
            {
                AppendStatus("ERROR: " + ex.Message);
                MessageBox.Show(this, ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally
            {
                _busy = false;
                _btnInstall.Enabled = true;
            }
        }
    }
}
