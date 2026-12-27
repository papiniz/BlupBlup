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
            ServicePointManager.DefaultConnectionLimit = 8;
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
        string _installDir;
        CancellationTokenSource _cts;
        bool _installing;

        public SetupForm(string initialDir)
        {
            _installDir = initialDir;
            Text = "BlupBlup Setup";
            FormBorderStyle = FormBorderStyle.None;
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(3, 16, 29);
            ClientSize = new Size(520, 520);
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

            _wv = new WebView2();
            _wv.Dock = DockStyle.Fill;
            _wv.DefaultBackgroundColor = Color.FromArgb(3, 16, 29);
            Controls.Add(_wv);

            Load += delegate { ApplyRoundRegion(); InitWebView(); };
            SizeChanged += delegate { ApplyRoundRegion(); };
            FormClosing += delegate { if (_cts != null) _cts.Cancel(); };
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
                var env = await CoreWebView2Environment.CreateAsync(null, userData, opts);
                await _wv.EnsureCoreWebView2Async(env);
                _wv.CoreWebView2.Settings.AreDefaultContextMenusEnabled = false;
                _wv.CoreWebView2.Settings.AreDevToolsEnabled = false;
                _wv.CoreWebView2.Settings.IsStatusBarEnabled = false;
                _wv.CoreWebView2.Settings.IsZoomControlEnabled = false;
                _wv.CoreWebView2.WebMessageReceived += OnWebMessage;

                string html = Program.ReadEmbeddedText("setup.html");
                _wv.NavigateToString(html);
                _wv.CoreWebView2.NavigationCompleted += delegate
                {
                    PostState(new Dictionary<string, object> { { "status", "idle" }, { "dir", _installDir } });
                };
            }
            catch (Exception ex)
            {
                MessageBox.Show("WebView2 başlatılamadı: " + ex.Message, "BlupBlup Setup", MessageBoxButtons.OK, MessageBoxIcon.Error);
                Close();
            }
        }

        void PostState(Dictionary<string, object> payload)
        {
            if (IsDisposed || _wv.CoreWebView2 == null) return;
            string json = _json.Serialize(payload);
            if (InvokeRequired)
                BeginInvoke((Action)(() => { if (!IsDisposed && _wv.CoreWebView2 != null) _wv.CoreWebView2.PostWebMessageAsJson(json); }));
            else
                _wv.CoreWebView2.PostWebMessageAsJson(json);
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
        const string DefaultVersion = "1.0.1";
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

                emit(new Dictionary<string, object> { { "status", "extracting" } });
                await Task.Run(delegate
                {
                    ExtractZipOverwrite(zipTemp, installDir, ct);
                    try { LongFs.Delete(zipTemp); } catch { }
                    File.WriteAllText(LongFs.P(verMarker), version);
                }, ct);
            }

            emit(new Dictionary<string, object> { { "status", "checking" } });
            string resourcesDir = Path.Combine(installDir, "resources");
            var missing = await Task.Run(delegate { return FindMissingContent(resourcesDir); }, ct);
            if (missing.Count > 0)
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
            LongFs.Delete(dstPath);
            LongFs.Move(part, dstPath);
        }

        static void ExtractZipOverwrite(string zipPath, string destDir, CancellationToken ct)
        {
            using (var archive = ZipFile.OpenRead(LongFs.P(zipPath)))
            {
                string fullDest = Path.GetFullPath(destDir).TrimEnd('\\') + Path.DirectorySeparatorChar;
                foreach (var entry in archive.Entries)
                {
                    ct.ThrowIfCancellationRequested();
                    string rel = entry.FullName.Replace('/', Path.DirectorySeparatorChar);
                    if (string.IsNullOrEmpty(entry.Name))
                    {
                        LongFs.EnsureDir(Path.Combine(fullDest, rel));
                        continue;
                    }
                    if (!string.IsNullOrEmpty(entry.Name))
                    {
                        if (rel.IndexOf("..", StringComparison.Ordinal) >= 0) continue;
                        string dst = Path.Combine(fullDest, rel);
                        LongFs.EnsureDir(Path.GetDirectoryName(dst));
                        string part = dst + ".tmp";
                        using (var es = entry.Open())
                        using (var fs = new FileStream(LongFs.P(part), FileMode.Create, FileAccess.Write, FileShare.None, 65536))
                        {
                            es.CopyTo(fs);
                        }
                        ReplaceAtomic(part, dst);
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

            long doneBytes = 0;
            long lastEmit = 0;
            foreach (var r in ranges)
            {
                ct.ThrowIfCancellationRequested();
                string url = "https://github.com/" + r.Repo + "/releases/download/" + r.TagName + "/openVaim-pack-" + r.Part + ".bin";
                long len = r.End - r.Start;
                byte[] body = null;
                Exception lastErr = null;
                for (int attempt = 1; attempt <= 4; attempt++)
                {
                    ct.ThrowIfCancellationRequested();
                    long attemptRead = 0;
                    bool shouldRetry = false;
                    try
                    {
                        var req = new HttpRequestMessage(HttpMethod.Get, url);
                        req.Headers.Range = new RangeHeaderValue(r.Start, r.End - 1);
                        using (var resp = await Http.SendAsync(req, HttpCompletionOption.ResponseHeadersRead, ct))
                        {
                            if ((int)resp.StatusCode != 206)
                                throw new Exception("Sunucu HTTP " + (int)resp.StatusCode + " döndürdü.");
                            byte[] tmp = new byte[len];
                            int pos = 0;
                            using (var s = await resp.Content.ReadAsStreamAsync())
                            {
                                while (pos < tmp.Length)
                                {
                                    int n = await s.ReadAsync(tmp, pos, Math.Min(131072, tmp.Length - pos), ct);
                                    if (n <= 0) break;
                                    pos += n;
                                    attemptRead += n;
                                    doneBytes += n;
                                    long now = Environment.TickCount;
                                    if (now - lastEmit > 160) { lastEmit = now; onProgress(doneBytes, totalBytes); }
                                }
                            }
                            if (pos != tmp.Length) throw new Exception("Paket indirmesi yarım kesildi.");
                            body = tmp;
                            break;
                        }
                    }
                    catch (Exception ex)
                    {
                        doneBytes -= attemptRead;
                        lastErr = ex;
                        if (attempt >= 4 || ct.IsCancellationRequested) throw;
                        shouldRetry = true;
                    }
                    if (shouldRetry) await Task.Delay(1200 * attempt, ct);
                }
                if (body == null) throw lastErr ?? new Exception("Paket indirilemedi.");
                onProgress(doneBytes, totalBytes);

                await Task.Run(delegate
                {
                    using (var sha = SHA256.Create())
                    {
                        foreach (var f in r.Files)
                        {
                            ct.ThrowIfCancellationRequested();
                            int off = (int)(f.Offset - r.Start);
                            byte[] outData;
                            if (f.Gz)
                            {
                                using (var ms = new MemoryStream(body, off, (int)f.Length, false))
                                using (var gz = new GZipStream(ms, CompressionMode.Decompress))
                                using (var outMs = new MemoryStream((int)f.Size))
                                {
                                    gz.CopyTo(outMs);
                                    outData = outMs.ToArray();
                                }
                            }
                            else
                            {
                                outData = new byte[f.Length];
                                Buffer.BlockCopy(body, off, outData, 0, (int)f.Length);
                            }
                            if (outData.Length != f.Size) throw new Exception("Dosya boyutu hatalı: " + f.Path);
                            byte[] hash = sha.ComputeHash(outData);
                            string hex = BitConverter.ToString(hash).Replace("-", "").ToLowerInvariant();
                            if (hex != f.Sha256) throw new Exception("SHA-256 doğrulama hatası: " + f.Path);
                            string target = Path.Combine(resourcesDir, f.Path.Replace('/', Path.DirectorySeparatorChar));
                            LongFs.EnsureDir(Path.GetDirectoryName(target));
                            string part = target + ".tmp";
                            LongFs.WriteBytes(part, outData);
                            ReplaceAtomic(part, target);
                        }
                    }
                }, ct);
            }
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
                string startMenu = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), "BlupBlup.lnk");
                CreateShortcut(startMenu, exePath, installDir);
                if (desktop)
                {
                    string deskPath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "BlupBlup.lnk");
                    CreateShortcut(deskPath, exePath, installDir);
                }
                using (var key = Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\BlupBlup"))
                {
                    if (key != null)
                    {
                        key.SetValue("DisplayName", "BlupBlup");
                        key.SetValue("DisplayVersion", version);
                        key.SetValue("Publisher", "papiniz");
                        key.SetValue("InstallLocation", installDir);
                        key.SetValue("DisplayIcon", exePath);
                        string uninstCmd = string.Format("cmd.exe /c rmdir /s /q \"{0}\" & del /q \"{1}\"", installDir, startMenu);
                        key.SetValue("UninstallString", uninstCmd);
                        key.SetValue("NoModify", 1, RegistryValueKind.DWord);
                        key.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                    }
                }
            }
            catch { }
        }

        static void CreateShortcut(string lnkPath, string targetPath, string workDir)
        {
            Type shellType = Type.GetTypeFromProgID("WScript.Shell");
            if (shellType == null) return;
            object shell = Activator.CreateInstance(shellType);
            object sc = shellType.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { lnkPath });
            sc.GetType().InvokeMember("TargetPath", BindingFlags.SetProperty, null, sc, new object[] { targetPath });
            sc.GetType().InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, sc, new object[] { workDir });
            sc.GetType().InvokeMember("IconLocation", BindingFlags.SetProperty, null, sc, new object[] { targetPath + ",0" });
            sc.GetType().InvokeMember("Save", BindingFlags.InvokeMethod, null, sc, null);
        }
    }
}
