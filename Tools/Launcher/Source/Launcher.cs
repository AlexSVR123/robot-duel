using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace RobotDuelLauncher {
    [DataContract] public class GameFile {
        [DataMember(Name="path")] public string Path;
        [DataMember(Name="bytes")] public long Bytes;
        [DataMember(Name="sha256")] public string Hash;
    }
    [DataContract] public class Asset {
        [DataMember(Name="name")] public string Name;
        [DataMember(Name="bytes")] public long Bytes;
        [DataMember(Name="sha256")] public string Hash;
        [DataMember(Name="baseVersion")] public string BaseVersion;
    }
    [DataContract] public class Manifest {
        [DataMember(Name="schema")] public int Schema;
        [DataMember(Name="version")] public string Version;
        [DataMember(Name="commit")] public string Commit;
        [DataMember(Name="entryPoint")] public string EntryPoint;
        [DataMember(Name="previousManifestUrl")] public string PreviousManifestUrl;
        [DataMember(Name="files")] public List<GameFile> Files;
        [DataMember(Name="full")] public Asset Full;
        [DataMember(Name="patch")] public Asset Patch;
        public string SourceUrl;
    }
    [DataContract] public class Installed {
        [DataMember(Name="current")] public string Current;
        [DataMember(Name="previous")] public string Previous;
        [DataMember(Name="currentDirectory")] public string CurrentDirectory;
        [DataMember(Name="previousDirectory")] public string PreviousDirectory;
        [DataMember(Name="autoUpdate")] public bool AutoUpdate = true;
    }
    [DataContract] public class ReleaseAsset {
        [DataMember(Name="name")] public string Name;
        [DataMember(Name="browser_download_url")] public string Url;
    }
    [DataContract] public class Release {
        [DataMember(Name="assets")] public List<ReleaseAsset> Assets;
    }
    public class UpdatePlan {
        public List<Manifest> Steps = new List<Manifest>();
        public bool UsePatches;
        public long Bytes;
    }

    public static class Json {
        public static T Read<T>(string text) {
            using(var s = new MemoryStream(Encoding.UTF8.GetBytes(text)))
                return (T)new DataContractJsonSerializer(typeof(T)).ReadObject(s);
        }
        public static string Write<T>(T obj) {
            using(var s = new MemoryStream()) {
                new DataContractJsonSerializer(typeof(T)).WriteObject(s, obj);
                return Encoding.UTF8.GetString(s.ToArray());
            }
        }
    }

    public class Updater : IDisposable {
        public const string Repository = "AlexSVR123/robot-duel";
        public const string ReleasePrefix = "https://github.com/" + Repository + "/releases/download/";
        public readonly string Root;
        public Installed State;
        readonly HttpClient http;
        readonly Action<string,int> report;
        public Updater(string root, Action<string,int> progress) {
            Root = System.IO.Path.GetFullPath(root);
            Directory.CreateDirectory(Root);
            Directory.CreateDirectory(System.IO.Path.Combine(Root,"versions"));
            Directory.CreateDirectory(System.IO.Path.Combine(Root,"downloads"));
            report = progress ?? ((s,p) => {});
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            http = new HttpClient();
            http.Timeout = TimeSpan.FromMinutes(60);
            http.DefaultRequestHeaders.UserAgent.ParseAdd("RobotDuelLauncher/0.1");
            http.DefaultRequestHeaders.Accept.ParseAdd("application/vnd.github+json");
            string statePath = System.IO.Path.Combine(Root,"state.json");
            State = File.Exists(statePath) ? Json.Read<Installed>(File.ReadAllText(statePath)) : new Installed();
            if(State.Current != null) VersionPath(State.Current);
            if(State.Previous != null) VersionPath(State.Previous);
            if(State.CurrentDirectory != null) VersionPath(State.CurrentDirectory);
            if(State.PreviousDirectory != null) VersionPath(State.PreviousDirectory);
        }
        public static string SafePath(string root, string relative) {
            if(String.IsNullOrWhiteSpace(relative) || relative.Contains("\\") || relative.Contains(":"))
                throw new InvalidDataException("Invalid package path.");
            var parts = relative.Split('/');
            if(parts.Any(p => p == ".." || p == "." || p.Length == 0 || p.EndsWith(".") || p.EndsWith(" ")))
                throw new InvalidDataException("Invalid package path.");
            string prefix = System.IO.Path.GetFullPath(root).TrimEnd('\\') + "\\";
            string full = System.IO.Path.GetFullPath(System.IO.Path.Combine(prefix,relative.Replace('/','\\')));
            if(!full.StartsWith(prefix,StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Package path escapes installation.");
            return full;
        }
        public string VersionPath(string version) {
            if(version == null || !Regex.IsMatch(version,@"\A[A-Za-z0-9][A-Za-z0-9._-]{0,159}\z"))
                throw new InvalidDataException("Invalid version identifier.");
            return SafePath(System.IO.Path.Combine(Root,"versions"),version);
        }
        public static string HashFile(string path) {
            using(var sha = SHA256.Create()) using(var stream = File.OpenRead(path))
                return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "").ToLowerInvariant();
        }
        public static void CheckManifest(Manifest m) {
            if(m == null || m.Schema != 1 || m.Files == null || m.Files.Count == 0 || m.Full == null)
                throw new InvalidDataException("Unsupported release manifest.");
            if(!Regex.IsMatch(m.Version ?? "",@"\A[A-Za-z0-9][A-Za-z0-9._-]{0,99}\z")) throw new InvalidDataException("Invalid release version.");
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach(var f in m.Files) {
                SafePath(System.IO.Path.GetTempPath(),f.Path);
                if(!seen.Add(f.Path) || f.Bytes < 0 || !Regex.IsMatch(f.Hash ?? "",@"\A[a-fA-F0-9]{64}\z"))
                    throw new InvalidDataException("Invalid file inventory.");
            }
            if(!seen.Contains(m.EntryPoint ?? "") || !m.EntryPoint.EndsWith(".exe",StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Game executable is missing from manifest.");
            foreach(var a in new [] {m.Full,m.Patch}) if(a != null) {
                if(a.Name != System.IO.Path.GetFileName(a.Name) || a.Name.IndexOfAny(new [] {'/', '\\', ':'}) >= 0 || a.Bytes <= 0 ||
                   !Regex.IsMatch(a.Hash ?? "",@"\A[a-fA-F0-9]{64}\z")) throw new InvalidDataException("Invalid download asset.");
            }
        }
        public static void VerifyTree(string root, Manifest manifest, CancellationToken ct) {
            foreach(var f in manifest.Files) {
                ct.ThrowIfCancellationRequested();
                string path = SafePath(root,f.Path);
                var info = new FileInfo(path);
                if(!info.Exists || info.Length != f.Bytes || !String.Equals(HashFile(path),f.Hash,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("File verification failed: " + f.Path);
                if((info.Attributes & FileAttributes.ReparsePoint) != 0) throw new InvalidDataException("Linked files are not supported.");
            }
        }
        public static void ExtractZip(string archive, string target, CancellationToken ct) {
            using(var zip = ZipFile.OpenRead(archive)) {
                var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                foreach(var entry in zip.Entries) {
                    ct.ThrowIfCancellationRequested();
                    string relative = entry.FullName.TrimEnd('/');
                    if(relative.Length == 0) continue;
                    string path = SafePath(target,relative);
                    if(!seen.Add(relative) || ((entry.ExternalAttributes >> 16) & 0xF000) == 0xA000)
                        throw new InvalidDataException("Duplicate or linked archive entry.");
                    if(entry.FullName.EndsWith("/")) Directory.CreateDirectory(path);
                    else { Directory.CreateDirectory(System.IO.Path.GetDirectoryName(path)); entry.ExtractToFile(path,false); }
                }
            }
        }
        static void CheckReleaseUrl(string url) {
            if(url == null || !url.StartsWith(ReleasePrefix,StringComparison.Ordinal) || new Uri(url).Scheme != "https")
                throw new InvalidDataException("Updates must come from the official Robot Duel repository.");
        }
        async Task<Manifest> GetManifest(string url, CancellationToken ct) {
            CheckReleaseUrl(url);
            using(var response = await http.GetAsync(url,ct)) {
                response.EnsureSuccessStatusCode();
                if(response.Content.Headers.ContentLength > 8 * 1024 * 1024) throw new InvalidDataException("Manifest too large.");
                string body = await response.Content.ReadAsStringAsync();
                if(body.Length > 8 * 1024 * 1024) throw new InvalidDataException("Manifest too large.");
                var m = Json.Read<Manifest>(body); CheckManifest(m); m.SourceUrl = url; return m;
            }
        }
        public async Task<Manifest> Latest(CancellationToken ct) {
            using(var response = await http.GetAsync("https://api.github.com/repos/"+Repository+"/releases/latest",ct)) {
                if(response.StatusCode == HttpStatusCode.NotFound) return null;
                response.EnsureSuccessStatusCode();
                var release = Json.Read<Release>(await response.Content.ReadAsStringAsync());
                var asset = (release.Assets ?? new List<ReleaseAsset>()).FirstOrDefault(a => a.Name == "release-manifest.json");
                if(asset == null) throw new InvalidDataException("The latest release has no launcher manifest yet.");
                return await GetManifest(asset.Url,ct);
            }
        }
        public static UpdatePlan Plan(Manifest latest, string current, IList<Manifest> history) {
            var plan = new UpdatePlan { Bytes = latest.Full.Bytes };
            if(current == latest.Version) { plan.Bytes=0; return plan; }
            if(current == null) return plan;
            var steps = new List<Manifest>();
            var m = latest;
            var seen = new HashSet<string>();
            for(int i=0; i<256; i++) {
                if(!seen.Add(m.Version) || m.Patch == null) return plan;
                steps.Add(m);
                if(m.Patch.BaseVersion == current) {
                    long total = steps.Sum(s => s.Patch.Bytes);
                    if(total < latest.Full.Bytes) { steps.Reverse(); plan.UsePatches=true; plan.Steps=steps; plan.Bytes=total; }
                    return plan;
                }
                m = history.FirstOrDefault(x => x.Version == m.Patch.BaseVersion);
                if(m == null) return plan;
            }
            return plan;
        }
        public async Task<UpdatePlan> MakePlan(Manifest latest, CancellationToken ct) {
            var history = new List<Manifest>();
            var m = latest;
            var seen = new HashSet<string>();
            for(int i=0; i<256 && State.Current != null && m.Version != State.Current; i++) {
                ct.ThrowIfCancellationRequested();
                if(!seen.Add(m.Version) || m.Patch == null || m.Patch.BaseVersion == State.Current || String.IsNullOrEmpty(m.PreviousManifestUrl)) break;
                try { m = await GetManifest(m.PreviousManifestUrl,ct); history.Add(m); }
                catch(HttpRequestException) { break; }
            }
            return Plan(latest,State.Current,history);
        }
        async Task<string> Download(Manifest manifest, Asset asset, CancellationToken ct) {
            string cache = SafePath(System.IO.Path.Combine(Root,"downloads"),asset.Hash.ToLowerInvariant()+".bin");
            if(File.Exists(cache) && new FileInfo(cache).Length == asset.Bytes && HashFile(cache).Equals(asset.Hash,StringComparison.OrdinalIgnoreCase)) return cache;
            string url = manifest.SourceUrl.Substring(0,manifest.SourceUrl.LastIndexOf('/')+1) + Uri.EscapeDataString(asset.Name);
            CheckReleaseUrl(url);
            string partial = cache+".partial";
            using(var response = await http.GetAsync(url,HttpCompletionOption.ResponseHeadersRead,ct)) {
                response.EnsureSuccessStatusCode();
                using(var input = await response.Content.ReadAsStreamAsync()) using(var output = new FileStream(partial,FileMode.Create,FileAccess.Write,FileShare.None,131072,true)) {
                    byte[] buffer = new byte[131072]; long received=0; int count; var watch=Stopwatch.StartNew(); long last=0;
                    while((count = await input.ReadAsync(buffer,0,buffer.Length,ct)) != 0) {
                        received += count;
                        if(received > asset.Bytes) throw new InvalidDataException("Download is larger than declared.");
                        await output.WriteAsync(buffer,0,count,ct);
                        if(watch.ElapsedMilliseconds-last > 150) {
                            report("Downloading " + (received/1048576) + " / " + (asset.Bytes/1048576) + " MB",(int)(received*100/asset.Bytes)); last=watch.ElapsedMilliseconds;
                        }
                    }
                }
            }
            report("Verifying download...",0);
            if(new FileInfo(partial).Length != asset.Bytes || !HashFile(partial).Equals(asset.Hash,StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Download verification failed. Please retry.");
            if(File.Exists(cache)) File.Delete(cache);
            File.Move(partial,cache); return cache;
        }
        public void SaveState() {
            string state=System.IO.Path.Combine(Root,"state.json"), temp=state+".next";
            File.WriteAllText(temp,Json.Write(State),new UTF8Encoding(false));
            if(File.Exists(state)) File.Replace(temp,state,state+".backup"); else File.Move(temp,state);
        }
        public async Task Install(Manifest latest, UpdatePlan plan, CancellationToken ct) {
            string initial=State.Current;
            string previousPath=initial == null ? null : VersionPath(State.CurrentDirectory ?? initial);
            if(plan.UsePatches) {
                report("Checking installed files...",0);
                try {
                    var old=Json.Read<Manifest>(File.ReadAllText(System.IO.Path.Combine(previousPath,"build-manifest.json")));
                    if(old.Version != initial) throw new InvalidDataException("Installed version does not match.");
                    await Task.Run(() => VerifyTree(previousPath,old,ct),ct);
                } catch(InvalidDataException) { plan = new UpdatePlan {Bytes=latest.Full.Bytes}; report("Installation needs repair; downloading full build.",0); }
                  catch(IOException) { plan = new UpdatePlan {Bytes=latest.Full.Bytes}; report("Installation needs repair; downloading full build.",0); }
                  catch(System.Runtime.Serialization.SerializationException) { plan = new UpdatePlan {Bytes=latest.Full.Bytes}; }
            }
            var steps = plan.UsePatches ? plan.Steps : new List<Manifest> { latest };
            foreach(var step in steps) {
                ct.ThrowIfCancellationRequested();
                var asset=plan.UsePatches ? step.Patch : step.Full;
                string download=await Download(step,asset,ct);
                string folder=step.Version+".install-"+Guid.NewGuid().ToString("N").Substring(0,8);
                string final=VersionPath(folder);
                string stage=VersionPath(step.Version+".staging-"+Guid.NewGuid().ToString("N").Substring(0,8));
                if(plan.UsePatches) {
                    report("Applying patch to " + step.Version + "...",0);
                    string patcher=System.IO.Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"hpatchz.exe");
                    var start=new ProcessStartInfo(patcher,"-C-all \""+previousPath+"\" \""+download+"\" \""+stage+"\"") {
                        UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Root
                    };
                    using(var process=Process.Start(start)) {
                        await Task.Run(() => { while(!process.WaitForExit(200)) { if(ct.IsCancellationRequested) { process.Kill(); ct.ThrowIfCancellationRequested(); } } },ct);
                        if(process.ExitCode != 0) throw new InvalidDataException("Patch failed; current game is unchanged. Use Repair to download a full build.");
                    }
                } else {
                    report("Unpacking game...",0); Directory.CreateDirectory(stage);
                    await Task.Run(() => ExtractZip(download,stage,ct),ct);
                }
                report("Verifying game files...",0);
                await Task.Run(() => VerifyTree(stage,step,ct),ct);
                var embedded=Json.Read<Manifest>(File.ReadAllText(System.IO.Path.Combine(stage,"build-manifest.json")));
                if(embedded.Version != step.Version) throw new InvalidDataException("Packaged version does not match release.");
                Directory.Move(stage,final); previousPath=final;
            }
            // Commit only after every step has passed verification. Existing versions and saves remain intact.
            var before=State;
            State=new Installed {Current=latest.Version,CurrentDirectory=System.IO.Path.GetFileName(previousPath),Previous=initial,PreviousDirectory=before.CurrentDirectory ?? initial,AutoUpdate=before.AutoUpdate};
            try { SaveState(); } catch { State=before; throw; }
            report("Ready to play",100);
        }
        public void Rollback() {
            if(State.Previous == null || !Directory.Exists(VersionPath(State.PreviousDirectory ?? State.Previous))) throw new InvalidOperationException("No previous version is available.");
            var before=State;
            State=new Installed {Current=before.Previous,CurrentDirectory=before.PreviousDirectory,Previous=before.Current,PreviousDirectory=before.CurrentDirectory,AutoUpdate=false};
            try { SaveState(); } catch {State=before;throw;}
        }
        public void Play() {
            if(State.Current == null) throw new InvalidOperationException("Install the game first.");
            string path=VersionPath(State.CurrentDirectory ?? State.Current);
            var m=Json.Read<Manifest>(File.ReadAllText(System.IO.Path.Combine(path,"build-manifest.json")));
            Process.Start(new ProcessStartInfo(SafePath(path,m.EntryPoint)){WorkingDirectory=path,UseShellExecute=true});
        }
        public void Dispose() {http.Dispose();}
    }

    public class LauncherForm : Form {
        readonly Label installed=new Label(), available=new Label(), status=new Label(), description=new Label();
        readonly Button update=new Button(), play=new Button(), check=new Button(), rollback=new Button(), repair=new Button();
        readonly CheckBox automatic=new CheckBox();
        readonly ProgressBar progress=new ProgressBar();
        readonly Updater updater;
        CancellationTokenSource cancellation;
        Manifest latest; UpdatePlan plan; bool busy;
        public LauncherForm(string dataRoot, bool preview = false) {
            Text="Robot Duel Launcher"; ClientSize=new Size(640,442); FormBorderStyle=FormBorderStyle.FixedSingle;
            MaximizeBox=false; StartPosition=FormStartPosition.CenterScreen; BackColor=Color.FromArgb(19,24,35);
            ForeColor=Color.FromArgb(234,238,246); Font=new Font("Segoe UI",14,FontStyle.Regular,GraphicsUnit.Pixel); AutoScaleMode=AutoScaleMode.None;
            var title=new Label {Text="ROBOT DUEL",Font=new Font("Segoe UI Semibold",40,FontStyle.Regular,GraphicsUnit.Pixel),Location=new Point(28,22),Size=new Size(490,55)};
            Controls.Add(title);
            description.Text="Your game. Always ready."; description.SetBounds(31,82,570,30); description.ForeColor=Color.FromArgb(157,170,191); Controls.Add(description);
            installed.SetBounds(31,139,570,25); available.SetBounds(31,169,570,25); Controls.Add(installed); Controls.Add(available);
            status.SetBounds(31,218,570,45); status.ForeColor=Color.FromArgb(188,199,217); Controls.Add(status);
            progress.SetBounds(31,270,578,8); Controls.Add(progress);
            Style(update,"Install",31,300,275,46,Color.FromArgb(249,183,55),Color.FromArgb(28,29,32));
            Style(play,"Play",320,300,289,46,Color.FromArgb(57,85,123),Color.White);
            Style(check,"Check for updates",31,366,175,30,Color.FromArgb(32,41,57),ForeColor);
            Style(rollback,"Roll back",216,366,120,30,Color.FromArgb(32,41,57),ForeColor);
            Style(repair,"Repair",346,366,100,30,Color.FromArgb(32,41,57),ForeColor);
            automatic.Text="Auto update"; automatic.SetBounds(466,369,145,28); Controls.Add(automatic);
            float dpiScale;using(var graphics=CreateGraphics())dpiScale=graphics.DpiX/96F;
            foreach(Control control in Controls) {
                control.SetBounds((int)(control.Left*dpiScale),(int)(control.Top*dpiScale),(int)(control.Width*dpiScale),(int)(control.Height*dpiScale));
                control.Font=new Font(control.Font.FontFamily,control.Font.Size*dpiScale,control.Font.Style,GraphicsUnit.Pixel);
            }
            ClientSize=new Size((int)(640*dpiScale),(int)(442*dpiScale));
            updater=new Updater(dataRoot,(s,p) => { if(IsHandleCreated) BeginInvoke((Action)(() => {status.Text=s;progress.Value=Math.Max(0,Math.Min(100,p));})); });
            automatic.Checked=updater.State.AutoUpdate;
            automatic.CheckedChanged += (s,e) => {updater.State.AutoUpdate=automatic.Checked;updater.SaveState();};
            check.Click += async (s,e) => await Check(false);
            update.Click += async (s,e) => {if(busy) cancellation.Cancel();else await Install(false);};
            repair.Click += async (s,e) => await Install(true);
            play.Click += (s,e) => {try{updater.Play();}catch(Exception ex){status.Text=ex.Message;}};
            rollback.Click += (s,e) => {try{updater.Rollback();automatic.Checked=false;RefreshState();status.Text="Previous version selected. Auto update is paused.";}catch(Exception ex){status.Text=ex.Message;}};
            if(!preview) Shown += async (s,e) => await Check(true);
            FormClosing += (s,e) => {if(busy){cancellation.Cancel();e.Cancel=true;status.Text="Cancelling safely. Close again when the update stops.";}};
            RefreshState();
        }
        void Style(Button b,string text,int x,int y,int w,int h,Color bg,Color fg) {
            b.Text=text;b.SetBounds(x,y,w,h);b.BackColor=bg;b.ForeColor=fg;b.FlatStyle=FlatStyle.Flat;b.FlatAppearance.BorderSize=0;b.Cursor=Cursors.Hand;Controls.Add(b);
        }
        void RefreshState() {
            installed.Text="Installed: " + (updater.State.Current ?? "not installed");
            available.Text="Latest: " + (latest == null ? "checking..." : latest.Version);
            play.Enabled=!busy && updater.State.Current != null;
            rollback.Enabled=!busy && updater.State.Previous != null;
            repair.Enabled=!busy && latest != null;
            check.Enabled=!busy; automatic.Enabled=!busy;
            update.Enabled=busy || (latest != null && latest.Version != updater.State.Current);
            update.Text=busy ? "Cancel update" : updater.State.Current == null ? "Install" : latest != null && latest.Version == updater.State.Current ? "Up to date" : "Update";
        }
        async Task Check(bool auto) {
            if(busy)return; busy=true; cancellation=new CancellationTokenSource();RefreshState();update.Enabled=false;status.Text="Checking GitHub Releases...";
            try {
                latest=await updater.Latest(cancellation.Token);
                if(latest == null) {available.Text="Latest: no published build yet";status.Text="The first release is being prepared. Installed builds can still be played.";return;}
                plan=await updater.MakePlan(latest,cancellation.Token);
                status.Text=latest.Version == updater.State.Current ? "You have the latest version." :
                    (plan.UsePatches ? "Patch update: " + plan.Steps.Count + " step(s), " : "Full download: ") + FormatBytes(plan.Bytes);
            } catch(Exception ex) {status.Text="Could not check updates. " + ex.Message;}
            finally {busy=false;RefreshState();if(latest==null)available.Text="Latest: unavailable";}
            if(auto && automatic.Checked && updater.State.Current != null && latest != null && latest.Version != updater.State.Current) await Install(false);
        }
        async Task Install(bool full) {
            if(busy || latest == null)return;
            busy=true;cancellation=new CancellationTokenSource();RefreshState();
            try {
                var chosen=full ? new UpdatePlan {Bytes=latest.Full.Bytes} : await updater.MakePlan(latest,cancellation.Token);
                await updater.Install(latest,chosen,cancellation.Token);
            } catch(OperationCanceledException) {status.Text="Update cancelled. Your installed game is unchanged.";}
              catch(Exception ex) {status.Text="Update stopped. " + ex.Message;}
            finally {busy=false;RefreshState();}
        }
        static string FormatBytes(long n) {return n >= 1073741824 ? (n/1073741824.0).ToString("0.00")+" GB" : (n/1048576.0).ToString("0.0")+" MB";}
        public void Preview(string output) {
            installed.Text="Installed: main-41-a18fe21";available.Text="Latest: main-44-7c841fb";
            status.Text="Patch update: 3 steps, 42.8 MB";update.Text="Update";update.Enabled=true;play.Enabled=true;rollback.Enabled=true;repair.Enabled=true;
            automatic.Checked=true;ShowInTaskbar=false;StartPosition=FormStartPosition.Manual;Location=new Point(-30000,-30000);Show();Application.DoEvents();
            using(var bitmap=new Bitmap(Width,Height)){DrawToBitmap(bitmap,new Rectangle(0,0,Width,Height));bitmap.Save(output);}Close();
        }
    }
    static class Program {
        [STAThread] static int Main(string[] args) {
            bool owns;
            using(var mutex=new Mutex(true,"Local\\RobotDuelLauncher",out owns)) {
                if(!owns){MessageBox.Show("Robot Duel Launcher is already running.");return 1;}
                Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
                try {
                    string root=System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"RobotDuelLauncher");
                    if(args.Length == 2 && args[0] == "--preview") {
                        root=System.IO.Path.Combine(System.IO.Path.GetTempPath(),"RobotDuelLauncherPreview-"+Guid.NewGuid().ToString("N"));
                        using(var form=new LauncherForm(root,true))form.Preview(args[1]);return 0;
                    }
                    Application.Run(new LauncherForm(root));return 0;
                } catch(Exception ex) {MessageBox.Show(ex.Message,"Robot Duel Launcher",MessageBoxButtons.OK,MessageBoxIcon.Error);return 1;}
            }
        }
    }
}
