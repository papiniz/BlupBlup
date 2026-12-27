using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace BlupBlupSetup
{
    static class Program
    {
        [DllImport("user32.dll")]
        static extern bool SetProcessDPIAware();

        [DllImport("kernel32.dll", SetLastError = true)]
        static extern bool SetDllDirectory(string lpPathName);

        static string LoaderDir;

        [STAThread]
        static void Main(string[] args)
        {
            try
            {
                AppContext.SetSwitch("Switch.System.IO.UseLegacyPathHandling", false);
                AppContext.SetSwitch("Switch.System.IO.BlockLongPaths", false);
            }
            catch { }
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12 | SecurityProtocolType.Tls11;
            ServicePointManager.DefaultConnectionLimit = 32;
            ServicePointManager.Expect100Continue = false;
            try { SetProcessDPIAware(); } catch { }

            ExtractWebView2Loader();
            AppDomain.CurrentDomain.AssemblyResolve += ResolveEmbeddedAssembly;

            bool silent = false;
            string argDir = null;
            foreach (string a in args)
            {
                if (string.Equals(a, "/S", StringComparison.OrdinalIgnoreCase) || string.Equals(a, "--silent", StringComparison.OrdinalIgnoreCase))
                    silent = true;
                else if (a.StartsWith("/D=", StringComparison.OrdinalIgnoreCase))
                    argDir = a.Substring(3).Trim('"');
            }

            if (silent)
            {
                string dir = string.IsNullOrEmpty(argDir) ? DefaultInstallDir() : argDir;
                InstallerEngine.RunAsync(dir, true, true, CancellationToken.None, delegate { }).GetAwaiter().GetResult();
                return;
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new SetupForm(string.IsNullOrEmpty(argDir) ? DefaultInstallDir() : argDir));
        }

        internal static string DefaultInstallDir()
        {
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", "BlupBlup");
        }

        static void ExtractWebView2Loader()
        {
            LoaderDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "BlupBlupSetup", "bin");
            Directory.CreateDirectory(LoaderDir);
            string dst = Path.Combine(LoaderDir, "WebView2Loader.dll");
            using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("WebView2Loader.dll"))
            {
                if (s != null)
                {
                    byte[] data = ReadAll(s);
                    bool needWrite = !File.Exists(dst) || new FileInfo(dst).Length != data.Length;
                    if (needWrite)
                    {
                        try { File.WriteAllBytes(dst, data); } catch { }
                    }
                }
            }
            try { SetDllDirectory(LoaderDir); } catch { }
        }

        static Assembly ResolveEmbeddedAssembly(object sender, ResolveEventArgs args)
        {
            string name = new AssemblyName(args.Name).Name + ".dll";
            using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (s == null) return null;
                return Assembly.Load(ReadAll(s));
            }
        }

        internal static byte[] ReadAll(Stream s)
        {
            using (MemoryStream ms = new MemoryStream())
            {
                s.CopyTo(ms);
                return ms.ToArray();
            }
        }

        internal static string ReadEmbeddedText(string name)
        {
            using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (s == null) return "";
                return Encoding.UTF8.GetString(ReadAll(s));
            }
        }
    }

    sealed class SetupForm : Form
    {
        [DllImport("gdi32.dll")]
        static extern IntPtr CreateRoundRectRgn(int nLeftRect, int nTopRect, int nRightRect, int nBottomRect, int nWidthEllipse, int nHeightEllipse);

        [DllImport("user32.dll")]
        static extern bool ReleaseCapture();

        [DllImport("user32.dll")]
        static extern IntPtr SendMessage(IntPtr hWnd, int Msg, int wParam, int lParam);

        const int WM_NCLBUTTONDOWN = 0xA1;
        const int HTCAPTION = 2;

        readonly WebView2 _wv;
        readonly JavaScriptSerializer _json = new JavaScriptSerializer() { MaxJsonLength = 64 * 1024 * 1024 };
        readonly Panel _nativePanel;
        readonly Label _nativeTitle;
        readonly Label _nativeStatus;
        readonly Label _nativeDirLbl;
        readonly ProgressBar _nativeBar;
        readonly Button _nativeInstallBtn;
        readonly Button _nativeBrowseBtn;
        readonly Button _nativeCloseBtn;
        string _installDir;
        CancellationTokenSource _cts;
        bool _installing;
        volatile bool _wvReady;
        bool _usingFallback;

        public SetupForm(string initialDir)
        {
            _installDir = initialDir;
            Text = "BlupBlup Setup";
            FormBorderStyle = FormBorderStyle.None;
            StartPosition = FormStartPosition.CenterScreen;
            ShowInTaskbar = true;
            BackColor = Color.FromArgb(3, 16, 29);
            ClientSize = new Size(520, 520);
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

            _nativePanel = new Panel { Dock = DockStyle.Fill, BackColor = Color.FromArgb(3, 16, 29) };
            _nativePanel.MouseDown += delegate { ReleaseCapture(); SendMessage(Handle, WM_NCLBUTTONDOWN, HTCAPTION, 0); };

            var closeX = new Button { Text = "X", Bounds = new Rectangle(474, 14, 32, 28), FlatStyle = FlatStyle.Flat, ForeColor = Color.FromArgb(148, 163, 184), BackColor = Color.FromArgb(12, 25, 42), Font = new Font("Segoe UI", 9f, FontStyle.Bold), Cursor = Cursors.Hand };
            closeX.FlatAppearance.BorderSize = 0;
            closeX.Click += delegate { if (_cts != null) _cts.Cancel(); Close(); };

            _nativeTitle = new Label { Text = "BLUPBLUP", Bounds = new Rectangle(40, 128, 440, 44), ForeColor = Color.White, Font = new Font("Segoe UI", 24f, FontStyle.Bold), TextAlign = ContentAlignment.MiddleCenter };
            _nativeStatus = new Label { Text = "Kurulum hazırlanıyor...", Bounds = new Rectangle(40, 182, 440, 44), ForeColor = Color.FromArgb(125, 211, 252), Font = new Font("Segoe UI", 10.5f, FontStyle.Regular), TextAlign = ContentAlignment.MiddleCenter };
            _nativeDirLbl = new Label { Text = initialDir, Bounds = new Rectangle(46, 240, 428, 28), ForeColor = Color.FromArgb(148, 163, 184), Font = new Font("Segoe UI", 8.5f), TextAlign = ContentAlignment.MiddleCenter };
            _nativeBar = new ProgressBar { Bounds = new Rectangle(60, 286, 400, 14), Maximum = 1000, Value = 0, Visible = false };
            _nativeInstallBtn = new Button { Text = "KUR / INSTALL", Bounds = new Rectangle(110, 328, 300, 46), FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(2, 132, 199), ForeColor = Color.White, Font = new Font("Segoe UI", 11f, FontStyle.Bold), Visible = false, Cursor = Cursors.Hand };
            _nativeInstallBtn.FlatAppearance.BorderSize = 0;
            _nativeInstallBtn.Click += delegate { if (!_installing) BeginInstall(_installDir, true, true); };
            _nativeBrowseBtn = new Button { Text = "Klasör Değiştir", Bounds = new Rectangle(110, 386, 144, 34), FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(15, 28, 46), ForeColor = Color.FromArgb(203, 213, 225), Font = new Font("Segoe UI", 9f, FontStyle.Bold), Visible = false, Cursor = Cursors.Hand };
            _nativeBrowseBtn.FlatAppearance.BorderColor = Color.FromArgb(51, 65, 85);
            _nativeBrowseBtn.Click += delegate
            {
                using (var fbd = new FolderBrowserDialog())
                {
                    fbd.SelectedPath = Directory.Exists(_installDir) ? _installDir : Program.DefaultInstallDir();
                    if (fbd.ShowDialog(this) == DialogResult.OK && !string.IsNullOrWhiteSpace(fbd.SelectedPath))
                    {
                        string picked = fbd.SelectedPath;
                        if (!string.Equals(Path.GetFileName(picked.TrimEnd('\\')), "BlupBlup", StringComparison.OrdinalIgnoreCase))
                            picked = Path.Combine(picked, "BlupBlup");
                        _installDir = picked;
                        _nativeDirLbl.Text = _installDir;
                    }
                }
            };
            _nativeCloseBtn = new Button { Text = "Kapat", Bounds = new Rectangle(266, 386, 144, 34), FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(15, 28, 46), ForeColor = Color.FromArgb(203, 213, 225), Font = new Font("Segoe UI", 9f, FontStyle.Bold), Visible = false, Cursor = Cursors.Hand };
            _nativeCloseBtn.FlatAppearance.BorderColor = Color.FromArgb(51, 65, 85);
            _nativeCloseBtn.Click += delegate { if (_cts != null) _cts.Cancel(); Close(); };

            _nativePanel.Controls.AddRange(new Control[] { closeX, _nativeTitle, _nativeStatus, _nativeDirLbl, _nativeBar, _nativeInstallBtn, _nativeBrowseBtn, _nativeCloseBtn });
            Controls.Add(_nativePanel);

            _wv = new WebView2();
            _wv.Dock = DockStyle.Fill;
            _wv.Visible = false;
            _wv.DefaultBackgroundColor = Color.FromArgb(3, 16, 29);
            Controls.Add(_wv);

            Shown += delegate { WindowState = FormWindowState.Normal; BringToFront(); Activate(); };
            Load += delegate { ApplyRoundRegion(); InitWebView(); };
            SizeChanged += delegate { ApplyRoundRegion(); };
            FormClosing += delegate { if (_cts != null) _cts.Cancel(); };
        }

        void ActivateFallbackUi(string reason = null)
        {
            if (IsDisposed || _wvReady && _wv.Visible) return;
            _usingFallback = true;
            _wv.Visible = false;
            _nativePanel.Visible = true;
            _nativePanel.BringToFront();
            _nativeBar.Visible = true;
            _nativeInstallBtn.Visible = true;
            _nativeBrowseBtn.Visible = true;
            _nativeCloseBtn.Visible = true;
            _nativeStatus.Text = string.IsNullOrEmpty(reason) ? "Kuruluma hazır. Başlatmak için KUR butonuna basın." : reason;
        }

        void ApplyRoundRegion()
        {
            int r = (int)Math.Round(36 * (DeviceDpi / 96.0));
            Region = Region.FromHrgn(CreateRoundRectRgn(0, 0, Width + 1, Height + 1, r, r));
        }

        async void InitWebView()
        {
            try
            {
                string userData = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "BlupBlupSetup", "wv2");
                Directory.CreateDirectory(userData);
                var opts = new CoreWebView2EnvironmentOptions("--autoplay-policy=no-user-gesture-required");
                var envTask = CoreWebView2Environment.CreateAsync(null, userData, opts);
                if (await Task.WhenAny(envTask, Task.Delay(4500)) != envTask)
                {
                    ActivateFallbackUi();
                    return;
                }
                var env = await envTask;
                var initTask = _wv.EnsureCoreWebView2Async(env);
                if (await Task.WhenAny(initTask, Task.Delay(4500)) != initTask)
                {
                    ActivateFallbackUi();
                    return;
                }
                await initTask;
                if (_usingFallback || IsDisposed) return;
                _wv.CoreWebView2.Settings.AreDefaultContextMenusEnabled = false;
                _wv.CoreWebView2.Settings.AreDevToolsEnabled = false;
                _wv.CoreWebView2.Settings.IsStatusBarEnabled = false;
                _wv.CoreWebView2.Settings.IsZoomControlEnabled = false;
                _wv.CoreWebView2.WebMessageReceived += OnWebMessage;
                _wvReady = true;

                string html = Program.ReadEmbeddedText("setup.html");
                _wv.CoreWebView2.NavigationCompleted += delegate
                {
                    if (_usingFallback || IsDisposed) return;
                    _wv.Visible = true;
                    _wv.BringToFront();
                    PostState(new Dictionary<string, object> { { "status", "idle" }, { "dir", _installDir } });
                };
                _wv.NavigateToString(html);
                await Task.Delay(3500);
                if (!IsDisposed && !_wv.Visible && !_usingFallback) ActivateFallbackUi();
            }
            catch
            {
                if (!IsDisposed) ActivateFallbackUi();
            }
        }

        void UpdateFallbackState(Dictionary<string, object> payload)
        {
            if (!_usingFallback || IsDisposed) return;
            string st = payload.ContainsKey("status") ? Convert.ToString(payload["status"]) : "";
            if (st == "connecting") _nativeStatus.Text = "GitHub sunucusuna bağlanılıyor...";
            else if (st == "checking") _nativeStatus.Text = "Oyun dosyaları kontrol ediliyor...";
            else if (st == "extracting")
            {
                long d = payload.ContainsKey("done") ? Convert.ToInt64(payload["done"]) : 0;
                long t = payload.ContainsKey("total") ? Convert.ToInt64(payload["total"]) : 0;
                _nativeBar.Value = t > 0 ? (int)Math.Max(0, Math.Min(1000, d * 1000 / t)) : 100;
                _nativeStatus.Text = "Dosyalar çıkarılıyor...";
            }
            else if (st == "downloading")
            {
                long d = payload.ContainsKey("done") ? Convert.ToInt64(payload["done"]) : 0;
                long t = payload.ContainsKey("total") ? Convert.ToInt64(payload["total"]) : 0;
                _nativeBar.Value = t > 0 ? (int)Math.Max(0, Math.Min(1000, d * 1000 / t)) : 0;
                double mbD = d / 1048576.0, mbT = t / 1048576.0;
                _nativeStatus.Text = t > 0 ? string.Format("İndiriliyor... {0:0.0} / {1:0.0} MB", mbD, mbT) : "İndiriliyor...";
            }
            else if (st == "done")
            {
                _nativeBar.Value = 1000;
                _nativeStatus.Text = "Kurulum tamamlandı!";
            }
            else if (st == "error")
            {
                _nativeInstallBtn.Enabled = true;
                _nativeInstallBtn.Text = "TEKRAR DENE";
                _nativeBrowseBtn.Enabled = true;
                string det = payload.ContainsKey("detail") ? Convert.ToString(payload["detail"]) : "Bağlantı veya izin hatası.";
                _nativeStatus.Text = "Hata: " + det;
            }
        }

        void PostState(Dictionary<string, object> payload)
        {
            if (IsDisposed) return;
            Action apply = delegate
            {
                try
                {
                    UpdateFallbackState(payload);
                    if (_wvReady && !IsDisposed && _wv != null && !_wv.IsDisposed && _wv.CoreWebView2 != null)
                        _wv.CoreWebView2.PostWebMessageAsJson(_json.Serialize(payload));
                }
                catch { }
            };
            if (InvokeRequired)
            {
                try
                {
                    if (!IsDisposed && IsHandleCreated) BeginInvoke(apply);
                }
                catch { }
            }
            else
            {
                apply();
            }
        }

        void OnWebMessage(object sender, CoreWebView2WebMessageReceivedEventArgs e)
        {
            try
            {
                var msg = _json.Deserialize<Dictionary<string, object>>(e.WebMessageAsJson);
                if (msg == null || !msg.ContainsKey("type")) return;
                string type = Convert.ToString(msg["type"]);
                if (type == "drag")
                {
                    ReleaseCapture();
                    SendMessage(Handle, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                }
                else if (type == "minimize")
                {
                    WindowState = FormWindowState.Minimized;
                }
                else if (type == "quit")
                {
                    if (_cts != null) _cts.Cancel();
                    Close();
                }
                else if (type == "browse" && !_installing)
                {
                    using (var fbd = new FolderBrowserDialog())
                    {
                        fbd.SelectedPath = Directory.Exists(_installDir) ? _installDir : Program.DefaultInstallDir();
                        fbd.Description = "BlupBlup kurulum klasörünü seçin";
                        if (fbd.ShowDialog(this) == DialogResult.OK && !string.IsNullOrWhiteSpace(fbd.SelectedPath))
                        {
                            string picked = fbd.SelectedPath;
                            if (!string.Equals(Path.GetFileName(picked.TrimEnd('\\')), "BlupBlup", StringComparison.OrdinalIgnoreCase))
                                picked = Path.Combine(picked, "BlupBlup");
                            _installDir = picked;
                            PostState(new Dictionary<string, object> { { "status", "dir" }, { "dir", _installDir } });
                        }
                    }
                }
                else if (type == "start" && !_installing)
                {
                    if (msg.ContainsKey("dir") && !string.IsNullOrWhiteSpace(Convert.ToString(msg["dir"])))
                        _installDir = Convert.ToString(msg["dir"]);
                    bool desk = !msg.ContainsKey("desktop") || Convert.ToBoolean(msg["desktop"]);
                    bool launch = !msg.ContainsKey("launch") || Convert.ToBoolean(msg["launch"]);
                    BeginInstall(_installDir, desk, launch);
                }
            }
            catch { }
        }

        async void BeginInstall(string targetDir, bool desktopShortcut, bool launchAfter)
        {
            _installing = true;
            if (_usingFallback)
            {
                _nativeInstallBtn.Enabled = false;
                _nativeBrowseBtn.Enabled = false;
            }
            _cts = new CancellationTokenSource();
            try
            {
                await InstallerEngine.RunAsync(targetDir, desktopShortcut, launchAfter, _cts.Token, delegate (Dictionary<string, object> st)
                {
                    PostState(st);
                });
                PostState(new Dictionary<string, object> { { "status", "done" } });
                await Task.Delay(620);
                Close();
            }
            catch (OperationCanceledException) { }
            catch (Exception ex)
            {
                _installing = false;
                PostState(new Dictionary<string, object>
                {
                    { "status", "error" },
                    { "title", "Kurulum durduruldu / Setup stopped" },
                    { "body", "İnternet bağlantınızı ve klasör izinlerini kontrol edip Tekrar Dene butonuna basın." },
                    { "detail", ex.Message }
                });
            }
        }
    }

    static class LongFs
    {
        public static string P(string path)
        {
            if (string.IsNullOrEmpty(path)) return path;
            string full = path.StartsWith(@"\\?\") ? path : Path.GetFullPath(path);
            if (full.StartsWith(@"\\?\")) return full;
            return full.StartsWith(@"\\") ? @"\\?\UNC\" + full.Substring(2) : @"\\?\" + full;
        }
        public static void EnsureDir(string dir)
        {
            if (string.IsNullOrEmpty(dir)) return;
            Directory.CreateDirectory(P(dir));
        }
        public static bool Exists(string file) { return File.Exists(P(file)); }
        public static long Length(string file) { return new FileInfo(P(file)).Length; }
        public static void Delete(string file) { if (Exists(file)) File.Delete(P(file)); }
        public static void Move(string src, string dst) { File.Move(P(src), P(dst)); }
        public static FileStream OpenWrite(string file, int buf = 65536)
        {
            return new FileStream(P(file), FileMode.Create, FileAccess.Write, FileShare.None, buf, true);
        }
        public static void WriteBytes(string file, byte[] data) { File.WriteAllBytes(P(file), data); }
    }

    static class InstallerEngine
    {
        const string DefaultVersion = "1.0.2";
        const string DefaultRepo = "papiniz/BlupBlup";

        static readonly HttpClient Http = CreateHttpClient();

        static HttpClient CreateHttpClient()
        {
            var handler = new HttpClientHandler() { AllowAutoRedirect = true, AutomaticDecompression = DecompressionMethods.None };
            var client = new HttpClient(handler);
            client.Timeout = TimeSpan.FromMinutes(30);
            client.DefaultRequestHeaders.UserAgent.ParseAdd("BlupBlup-Setup/" + DefaultVersion);
            return client;
        }

        static async Task<string> ResolveLatestTagAsync(CancellationToken ct)
        {
            try
            {
                string raw = await Http.GetStringAsync("https://api.github.com/repos/" + DefaultRepo + "/releases/latest");
                var ser = new JavaScriptSerializer();
                var obj = ser.Deserialize<Dictionary<string, object>>(raw);
                if (obj != null && obj.ContainsKey("tag_name"))
                {
                    string t = Convert.ToString(obj["tag_name"]);
                    if (!string.IsNullOrWhiteSpace(t)) return t.Trim();
                }
            }
            catch { }
            return "v" + DefaultVersion;
        }

        static Task RunLowPriorityAsync(Action action, CancellationToken ct)
        {
            var tcs = new TaskCompletionSource<object>();
            var t = new Thread(() =>
            {
                try
                {
                    ct.ThrowIfCancellationRequested();
                    action();
                    tcs.TrySetResult(null);
                }
                catch (OperationCanceledException) { tcs.TrySetCanceled(); }
                catch (Exception ex) { tcs.TrySetException(ex); }
            });
            t.IsBackground = true;
            t.Priority = ThreadPriority.BelowNormal;
            t.Start();
            return tcs.Task;
        }

        public static async Task RunAsync(string installDir, bool desktopShortcut, bool launchAfter, CancellationToken ct, Action<Dictionary<string, object>> emit)
        {
            LongFs.EnsureDir(installDir);
            StopRunningApp();

            string latestTag = await ResolveLatestTagAsync(ct);
            string version = latestTag.TrimStart('v', 'V');
            string releaseBase = "https://github.com/" + DefaultRepo + "/releases/download/" + latestTag + "/";

            string exePath = Path.Combine(installDir, "BlupBlup.exe");
            string asarPath = Path.Combine(installDir, "resources", "app.asar");
            string verMarker = Path.Combine(installDir, ".blupblup-version");
            bool clientReady = LongFs.Exists(exePath) && LongFs.Exists(asarPath) &&
                LongFs.Exists(verMarker) && File.ReadAllText(LongFs.P(verMarker)).Trim() == version;

            if (!clientReady)
            {
                emit(new Dictionary<string, object> { { "status", "connecting" } });
                string zipTemp = Path.Combine(Path.GetTempPath(), "blupblup-app-" + version + ".zip");
                await DownloadFileAsync(releaseBase + "BlupBlup-App.zip", zipTemp, ct, delegate (long done, long total)
                {
                    emit(new Dictionary<string, object>
                    {
                        { "status", "downloading" }, { "phase", "client" }, { "done", done }, { "total", total }
                    });
                });

                emit(new Dictionary<string, object> { { "status", "extracting" }, { "done", 0L }, { "total", 0L } });
                await RunLowPriorityAsync(delegate
                {
                    ExtractZipOverwrite(zipTemp, installDir, ct, delegate (long done, long total)
                    {
                        emit(new Dictionary<string, object> { { "status", "extracting" }, { "done", done }, { "total", total } });
                    });
                    try { LongFs.Delete(zipTemp); } catch { }
                    File.WriteAllText(LongFs.P(verMarker), version);
                }, ct);
            }

            CreateShortcutsAndUninstall(installDir, exePath, version, desktopShortcut);

            emit(new Dictionary<string, object> { { "status", "checking" } });
            string resourcesDir = Path.Combine(installDir, "resources");
            List<string> missing = null;
            await RunLowPriorityAsync(delegate { missing = FindMissingContent(resourcesDir); }, ct);
            if (missing != null && missing.Count > 0)
            {
                emit(new Dictionary<string, object> { { "status", "connecting" } });
                await DownloadContentAsync(releaseBase, resourcesDir, missing, ct, delegate (long done, long total)
                {
                    emit(new Dictionary<string, object>
                    {
                        { "status", "downloading" }, { "phase", "assets" }, { "done", done }, { "total", total }
                    });
                });
            }

            CreateShortcutsAndUninstall(installDir, exePath, version, desktopShortcut);

            if (launchAfter && File.Exists(exePath))
            {
                Process.Start(new ProcessStartInfo(exePath) { WorkingDirectory = installDir, UseShellExecute = true });
            }
        }

        static void StopRunningApp()
        {
            foreach (string procName in new[] { "BlupBlup", "aimval-engine" })
            {
                try
                {
                    foreach (Process p in Process.GetProcessesByName(procName))
                    {
                        try { p.Kill(); p.WaitForExit(1500); } catch { }
                    }
                }
                catch { }
            }
        }

        static async Task DownloadFileAsync(string url, string dstPath, CancellationToken ct, Action<long, long> onProgress)
        {
            string part = dstPath + ".part";
            long totalLen = -1;
            bool supportsRange = false;
            try
            {
                var probeReq = new HttpRequestMessage(HttpMethod.Get, url);
                probeReq.Headers.Range = new RangeHeaderValue(0, 0);
                using (var probeResp = await Http.SendAsync(probeReq, HttpCompletionOption.ResponseHeadersRead, ct))
                {
                    if ((int)probeResp.StatusCode == 206 && probeResp.Content.Headers.ContentRange != null && probeResp.Content.Headers.ContentRange.Length.HasValue)
                    {
                        totalLen = probeResp.Content.Headers.ContentRange.Length.Value;
                        supportsRange = totalLen > 8 * 1024 * 1024;
                    }
                }
            }
            catch { }

            if (supportsRange)
            {
                const long CHUNK = 4L * 1024 * 1024;
                const int CONNS = 6;
                var slices = new List<long[]>();
                for (long a = 0; a < totalLen; a += CHUNK)
                    slices.Add(new long[] { a, Math.Min(totalLen - 1, a + CHUNK - 1) });

                LongFs.EnsureDir(Path.GetDirectoryName(part));
                using (var fs = new FileStream(LongFs.P(part), FileMode.Create, FileAccess.Write, FileShare.ReadWrite, 65536))
                {
                    fs.SetLength(totalLen);
                }

                long done = 0;
                long lastEmit = 0;
                object emitLock = new object();
                object fileLock = new object();
                using (var gate = new SemaphoreSlim(CONNS))
                {
                    var tasks = new List<Task>();
                    foreach (var sl in slices)
                    {
                        long sStart = sl[0], sEnd = sl[1];
                        tasks.Add(Task.Run(async delegate
                        {
                            await gate.WaitAsync(ct);
                            try
                            {
                                byte[] buf = await FetchRangePieceAsync(url, sStart, sEnd, ct, delegate (int delta)
                                {
                                    long cur = Interlocked.Add(ref done, delta);
                                    long now = Environment.TickCount;
                                    lock (emitLock)
                                    {
                                        if (now - lastEmit > 160) { lastEmit = now; onProgress(cur, totalLen); }
                                    }
                                });
                                lock (fileLock)
                                {
                                    using (var fs = new FileStream(LongFs.P(part), FileMode.Open, FileAccess.Write, FileShare.ReadWrite, 65536))
                                    {
                                        fs.Seek(sStart, SeekOrigin.Begin);
                                        fs.Write(buf, 0, buf.Length);
                                    }
                                }
                            }
                            finally { gate.Release(); }
                        }, ct));
                    }
                    await Task.WhenAll(tasks);
                }
                onProgress(totalLen, totalLen);
            }
            else
            {
                using (var resp = await Http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, ct))
                {
                    if (!resp.IsSuccessStatusCode)
                        throw new Exception(string.Format("HTTP {0} ({1})", (int)resp.StatusCode, url));
                    long total = resp.Content.Headers.ContentLength ?? 0;
                    long done = 0;
                    long lastEmit = 0;
                    using (var src = await resp.Content.ReadAsStreamAsync())
                    using (var fs = LongFs.OpenWrite(part, 131072))
                    {
                        byte[] buf = new byte[131072];
                        int read;
                        while ((read = await src.ReadAsync(buf, 0, buf.Length, ct)) > 0)
                        {
                            await fs.WriteAsync(buf, 0, read, ct);
                            done += read;
                            long now = Environment.TickCount;
                            if (now - lastEmit > 160) { lastEmit = now; onProgress(done, total); }
                        }
                    }
                    onProgress(done, total);
                }
            }
            LongFs.Delete(dstPath);
            LongFs.Move(part, dstPath);
        }

        static async Task<byte[]> FetchRangePieceAsync(string url, long start, long end, CancellationToken ct, Action<int> onDelta)
        {
            long expected = end - start + 1;
            Exception lastErr = null;
            for (int attempt = 1; attempt <= 4; attempt++)
            {
                ct.ThrowIfCancellationRequested();
                long readThisTry = 0;
                bool shouldDelay = false;
                try
                {
                    var req = new HttpRequestMessage(HttpMethod.Get, url);
                    req.Headers.Range = new RangeHeaderValue(start, end);
                    using (var resp = await Http.SendAsync(req, HttpCompletionOption.ResponseHeadersRead, ct))
                    {
                        if ((int)resp.StatusCode != 206)
                            throw new Exception("Sunucu HTTP " + (int)resp.StatusCode + " döndürdü.");
                        byte[] data = new byte[expected];
                        int pos = 0;
                        using (var s = await resp.Content.ReadAsStreamAsync())
                        {
                            while (pos < data.Length)
                            {
                                int n = await s.ReadAsync(data, pos, Math.Min(131072, data.Length - pos), ct);
                                if (n <= 0) break;
                                pos += n;
                                readThisTry += n;
                                onDelta(n);
                            }
                        }
                        if (pos != data.Length) throw new Exception("Paket indirmesi yarım kesildi.");
                        return data;
                    }
                }
                catch (Exception ex)
                {
                    if (readThisTry > 0) onDelta((int)(-readThisTry));
                    lastErr = ex;
                    if (attempt >= 4 || ct.IsCancellationRequested) throw;
                    shouldDelay = true;
                }
                if (shouldDelay) await Task.Delay(900 * attempt, ct);
            }
            throw lastErr ?? new Exception("Parça indirilemedi.");
        }

        static void ExtractZipOverwrite(string zipPath, string destDir, CancellationToken ct, Action<long, long> onProgress)
        {
            using (var archive = ZipFile.OpenRead(LongFs.P(zipPath)))
            {
                string fullDest = Path.GetFullPath(destDir).TrimEnd('\\') + Path.DirectorySeparatorChar;
                long total = archive.Entries.Count;
                long done = 0;
                long lastEmit = 0;
                byte[] copyBuf = new byte[65536];
                foreach (var entry in archive.Entries)
                {
                    ct.ThrowIfCancellationRequested();
                    done++;
                    string rel = entry.FullName.Replace('/', Path.DirectorySeparatorChar);
                    if (string.IsNullOrEmpty(entry.Name))
                    {
                        LongFs.EnsureDir(Path.Combine(fullDest, rel));
                    }
                    else if (rel.IndexOf("..", StringComparison.Ordinal) < 0)
                    {
                        string dst = Path.Combine(fullDest, rel);
                        bool skipSame = !rel.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) &&
                            !rel.EndsWith(".asar", StringComparison.OrdinalIgnoreCase) &&
                            !rel.EndsWith(".dll", StringComparison.OrdinalIgnoreCase) &&
                            LongFs.Exists(dst) && LongFs.Length(dst) == entry.Length;
                        if (!skipSame)
                        {
                            LongFs.EnsureDir(Path.GetDirectoryName(dst));
                            bool existed = LongFs.Exists(dst);
                            string writePath = existed ? dst + ".tmp" : dst;
                            using (var es = entry.Open())
                            using (var fs = new FileStream(LongFs.P(writePath), FileMode.Create, FileAccess.Write, FileShare.None, 65536))
                            {
                                int n;
                                while ((n = es.Read(copyBuf, 0, copyBuf.Length)) > 0) fs.Write(copyBuf, 0, n);
                            }
                            if (existed) ReplaceAtomic(writePath, dst);
                        }
                    }
                    long now = Environment.TickCount;
                    if (now - lastEmit > 160 || done == total)
                    {
                        lastEmit = now;
                        onProgress(done, total);
                    }
                }
            }
        }

        static List<string> FindMissingContent(string resourcesDir)
        {
            var json = new JavaScriptSerializer() { MaxJsonLength = 32 * 1024 * 1024 };
            var doc = json.Deserialize<Dictionary<string, object>>(Program.ReadEmbeddedText("content-list.json"));
            var rawFiles = doc != null && doc.ContainsKey("files") ? doc["files"] as object[] : null;
            var missing = new List<string>();
            if (rawFiles == null) return missing;
            foreach (object rowObj in rawFiles)
            {
                var row = rowObj as object[];
                if (row == null || row.Length < 2) continue;
                string rel = Convert.ToString(row[0]);
                long size = Convert.ToInt64(row[1]);
                string full = Path.Combine(resourcesDir, rel.Replace('/', Path.DirectorySeparatorChar));
                if (!LongFs.Exists(full) || LongFs.Length(full) != size)
                    missing.Add(rel);
            }
            return missing;
        }

        sealed class ManifestEntry
        {
            public string Path;
            public string Sha256;
            public long Size;
            public string Repo;
            public string TagName;
            public int Part;
            public long Offset;
            public long Length;
            public bool Gz;
        }

        sealed class PackRange
        {
            public string Repo;
            public string TagName;
            public int Part;
            public long Start;
            public long End;
            public List<ManifestEntry> Files = new List<ManifestEntry>();
        }

        static async Task DownloadContentAsync(string releaseBase, string resourcesDir, List<string> missingPaths, CancellationToken ct, Action<long, long> onProgress)
        {
            string mText = await Http.GetStringAsync(releaseBase + "openVaim-manifest.json");
            var ser = new JavaScriptSerializer() { MaxJsonLength = 64 * 1024 * 1024 };
            var mObj = ser.Deserialize<Dictionary<string, object>>(mText);
            var filesArr = mObj["files"] as object[];
            var byPath = new Dictionary<string, ManifestEntry>();
            foreach (object fo in filesArr)
            {
                var f = fo as Dictionary<string, object>;
                if (f == null) continue;
                var me = new ManifestEntry
                {
                    Path = Convert.ToString(f["path"]),
                    Sha256 = Convert.ToString(f["sha256"]).ToLowerInvariant(),
                    Size = Convert.ToInt64(f["size"]),
                    Repo = f.ContainsKey("repo") ? Convert.ToString(f["repo"]) : DefaultRepo,
                    TagName = Convert.ToString(f["tag"]),
                    Part = Convert.ToInt32(f["part"]),
                    Offset = Convert.ToInt64(f["offset"]),
                    Length = Convert.ToInt64(f["length"]),
                    Gz = Convert.ToBoolean(f["gz"]),
                };
                if (string.IsNullOrWhiteSpace(me.Repo)) me.Repo = DefaultRepo;
                byPath[me.Path] = me;
            }

            var needed = new List<ManifestEntry>();
            long totalBytes = 0;
            foreach (string rel in missingPaths)
            {
                ManifestEntry me;
                if (!byPath.TryGetValue(rel, out me))
                    throw new Exception("Manifest dosyası eksik: " + rel);
                needed.Add(me);
                totalBytes += me.Length;
            }
            needed.Sort((a, b) =>
            {
                int c = string.CompareOrdinal(a.Repo, b.Repo);
                if (c != 0) return c;
                c = string.CompareOrdinal(a.TagName, b.TagName);
                if (c != 0) return c;
                c = a.Part.CompareTo(b.Part);
                return c != 0 ? c : a.Offset.CompareTo(b.Offset);
            });

            var ranges = new List<PackRange>();
            const long MERGE_GAP = 1024 * 1024;
            const long MAX_RANGE = 16L * 1024 * 1024;
            foreach (var f in needed)
            {
                var last = ranges.Count > 0 ? ranges[ranges.Count - 1] : null;
                long fEnd = f.Offset + f.Length;
                if (last != null && last.Repo == f.Repo && last.TagName == f.TagName && last.Part == f.Part &&
                    f.Offset - last.End <= MERGE_GAP && fEnd - last.Start <= MAX_RANGE)
                {
                    last.End = Math.Max(last.End, fEnd);
                    last.Files.Add(f);
                }
                else
                {
                    var pr = new PackRange { Repo = f.Repo, TagName = f.TagName, Part = f.Part, Start = f.Offset, End = fEnd };
                    pr.Files.Add(f);
                    ranges.Add(pr);
                }
            }

            ranges.Sort((a, b) =>
            {
                bool aMap = a.Files.Exists(x => x.Path.IndexOf("/maps/", StringComparison.OrdinalIgnoreCase) >= 0 && x.Path.EndsWith(".pack", StringComparison.OrdinalIgnoreCase));
                bool bMap = b.Files.Exists(x => x.Path.IndexOf("/maps/", StringComparison.OrdinalIgnoreCase) >= 0 && x.Path.EndsWith(".pack", StringComparison.OrdinalIgnoreCase));
                if (aMap != bMap) return aMap ? -1 : 1;
                return 0;
            });

            long doneBytes = 0;
            long lastEmit = 0;
            object emitLock = new object();
            const long PIECE_BYTES = 4L * 1024 * 1024;
            const int HTTP_CONNS = 6;
            const int RANGE_CONNS = 2;

            using (var httpGate = new SemaphoreSlim(HTTP_CONNS))
            using (var rangeGate = new SemaphoreSlim(RANGE_CONNS))
            {
                var rangeTasks = new List<Task>();
                foreach (var r in ranges)
                {
                    var range = r;
                    rangeTasks.Add(Task.Run(async delegate
                    {
                        await rangeGate.WaitAsync(ct);
                        try
                        {
                            ct.ThrowIfCancellationRequested();
                            string url = "https://github.com/" + range.Repo + "/releases/download/" + range.TagName + "/openVaim-pack-" + range.Part + ".bin";
                            long len = range.End - range.Start;
                            byte[] body = new byte[len];
                            var pieceTasks = new List<Task>();
                            for (long pOff = 0; pOff < len; pOff += PIECE_BYTES)
                            {
                                long localOff = pOff;
                                long pLen = Math.Min(PIECE_BYTES, len - localOff);
                                long absStart = range.Start + localOff;
                                long absEnd = absStart + pLen - 1;
                                pieceTasks.Add(Task.Run(async delegate
                                {
                                    await httpGate.WaitAsync(ct);
                                    try
                                    {
                                        byte[] chunk = await FetchRangePieceAsync(url, absStart, absEnd, ct, delegate (int delta)
                                        {
                                            long cur = Interlocked.Add(ref doneBytes, delta);
                                            long now = Environment.TickCount;
                                            lock (emitLock)
                                            {
                                                if (now - lastEmit > 160) { lastEmit = now; onProgress(cur, totalBytes); }
                                            }
                                        });
                                        Buffer.BlockCopy(chunk, 0, body, (int)localOff, chunk.Length);
                                    }
                                    finally { httpGate.Release(); }
                                }, ct));
                            }
                            await Task.WhenAll(pieceTasks);

                            await RunLowPriorityAsync(delegate
                            {
                                byte[] ioBuf = new byte[65536];
                                foreach (var f in range.Files)
                                {
                                    ct.ThrowIfCancellationRequested();
                                    int off = (int)(f.Offset - range.Start);
                                    string target = Path.Combine(resourcesDir, f.Path.Replace('/', Path.DirectorySeparatorChar));
                                    LongFs.EnsureDir(Path.GetDirectoryName(target));
                                    bool existed = LongFs.Exists(target);
                                    string writePath = existed ? target + ".tmp" : target;

                                    long written = 0;
                                    string hex;
                                    using (var sha = SHA256.Create())
                                    using (var fs = new FileStream(LongFs.P(writePath), FileMode.Create, FileAccess.Write, FileShare.None, 65536))
                                    using (var cs = new CryptoStream(fs, sha, CryptoStreamMode.Write))
                                    {
                                        if (f.Gz)
                                        {
                                            using (var ms = new MemoryStream(body, off, (int)f.Length, false))
                                            using (var gz = new GZipStream(ms, CompressionMode.Decompress))
                                            {
                                                int n;
                                                while ((n = gz.Read(ioBuf, 0, ioBuf.Length)) > 0)
                                                {
                                                    cs.Write(ioBuf, 0, n);
                                                    written += n;
                                                }
                                            }
                                        }
                                        else
                                        {
                                            int rem = (int)f.Length;
                                            int cur = off;
                                            while (rem > 0)
                                            {
                                                int step = Math.Min(65536, rem);
                                                cs.Write(body, cur, step);
                                                cur += step;
                                                rem -= step;
                                                written += step;
                                            }
                                        }
                                        cs.FlushFinalBlock();
                                        hex = BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant();
                                    }

                                    if (written != f.Size)
                                    {
                                        try { LongFs.Delete(writePath); } catch { }
                                        throw new Exception("Dosya boyutu hatalı: " + f.Path);
                                    }
                                    if (hex != f.Sha256)
                                    {
                                        try { LongFs.Delete(writePath); } catch { }
                                        throw new Exception("SHA-256 doğrulama hatası: " + f.Path);
                                    }
                                    if (existed) ReplaceAtomic(writePath, target);
                                }
                            }, ct);
                        }
                        finally { rangeGate.Release(); }
                    }, ct));
                }
                await Task.WhenAll(rangeTasks);
            }
            onProgress(totalBytes, totalBytes);
        }

        static void ReplaceAtomic(string part, string dst)
        {
            for (int i = 0; ; i++)
            {
                try
                {
                    LongFs.Delete(dst);
                    LongFs.Move(part, dst);
                    return;
                }
                catch
                {
                    if (i >= 10) throw;
                    Thread.Sleep(150 * (i + 1));
                }
            }
        }

        static void CreateShortcutsAndUninstall(string installDir, string exePath, string version, bool desktop)
        {
            try
            {
                string iconPath = Path.Combine(installDir, "BlupBlup.ico");
                try
                {
                    using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("blupblup.ico"))
                    {
                        if (s != null) LongFs.WriteBytes(iconPath, Program.ReadAll(s));
                    }
                }
                catch { }
                string iconLoc = LongFs.Exists(iconPath) ? iconPath : (exePath + ",0");

                string startMenu = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), "BlupBlup.lnk");
                CreateShortcut(startMenu, exePath, installDir, iconLoc);
                if (desktop)
                {
                    string d1 = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                    string d2 = Environment.GetFolderPath(Environment.SpecialFolder.Desktop);
                    if (!string.IsNullOrWhiteSpace(d1)) CreateShortcut(Path.Combine(d1, "BlupBlup.lnk"), exePath, installDir, iconLoc);
                    if (!string.IsNullOrWhiteSpace(d2) && !string.Equals(d1, d2, StringComparison.OrdinalIgnoreCase))
                        CreateShortcut(Path.Combine(d2, "BlupBlup.lnk"), exePath, installDir, iconLoc);
                }
                using (var key = Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\BlupBlup"))
                {
                    if (key != null)
                    {
                        key.SetValue("DisplayName", "BlupBlup");
                        key.SetValue("DisplayVersion", version);
                        key.SetValue("Publisher", "papiniz");
                        key.SetValue("InstallLocation", installDir);
                        key.SetValue("DisplayIcon", iconLoc);
                        string uninstCmd = string.Format("cmd.exe /c rmdir /s /q \"{0}\" & del /q \"{1}\"", installDir, startMenu);
                        key.SetValue("UninstallString", uninstCmd);
                        key.SetValue("NoModify", 1, RegistryValueKind.DWord);
                        key.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                    }
                }
            }
            catch { }
        }

        static void CreateShortcut(string lnkPath, string targetPath, string workDir, string iconLoc)
        {
            Type shellType = Type.GetTypeFromProgID("WScript.Shell");
            if (shellType == null) return;
            object shell = Activator.CreateInstance(shellType);
            object sc = shellType.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnkPath });
            sc.GetType().InvokeMember("TargetPath", BindingFlags.SetProperty, null, sc, new object[] { targetPath });
            sc.GetType().InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, sc, new object[] { workDir });
            sc.GetType().InvokeMember("IconLocation", BindingFlags.SetProperty, null, sc, new object[] { iconLoc });
            sc.GetType().InvokeMember("Description", BindingFlags.SetProperty, null, sc, new object[] { "BlupBlup" });
            sc.GetType().InvokeMember("Save", BindingFlags.InvokeMethod, null, sc, null);
        }
    }
}
