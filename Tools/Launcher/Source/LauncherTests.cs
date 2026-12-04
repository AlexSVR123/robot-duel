using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
using RobotDuelLauncher;

class LauncherTests {
    class Feed : HttpMessageHandler {
        public Dictionary<string,string> Responses=new Dictionary<string,string>();
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request,CancellationToken ct) {
            string body;
            return Task.FromResult(Responses.TryGetValue(request.RequestUri.AbsoluteUri,out body) ? new HttpResponseMessage(HttpStatusCode.OK){Content=new StringContent(body)} : new HttpResponseMessage(HttpStatusCode.NotFound));
        }
    }
    static int checks;
    static void Check(bool ok,string label){if(!ok)throw new Exception("FAIL: "+label);checks++;Console.WriteLine("PASS: "+label);}
    static void Reject(Action action,string label){bool rejected=false;try{action();}catch(Exception){rejected=true;}Check(rejected,label);}
    static Manifest Load(string path){var m=Json.Read<Manifest>(File.ReadAllText(Path.Combine(path,"release-manifest.json")));m.SourceUrl=Updater.ReleasePrefix+m.Version+"/release-manifest.json";return m;}
    static void Cache(string root,string release,Asset asset){Directory.CreateDirectory(Path.Combine(root,"downloads"));File.Copy(Path.Combine(release,asset.Name),Path.Combine(root,"downloads",asset.Hash+".bin"),true);}
    static Release PreviewRelease(string branch,string tag,long id) {
        return new Release {Tag=tag,Body=Branches.Marker(branch),Prerelease=true,Id=id,PublishedAt="2026-12-02T22:00:00Z",
            Assets=new List<ReleaseAsset>{new ReleaseAsset{Name="release-manifest.json",Url=Updater.ReleasePrefix+tag+"/release-manifest.json"}}};
    }
    static int Main(string[] args) {
        try {
            string fixtures=Path.GetFullPath(args[0]),root=Path.Combine(fixtures,"install");
            Manifest a=Load(Path.Combine(fixtures,"v1")),b=Load(Path.Combine(fixtures,"v2")),c=Load(Path.Combine(fixtures,"v3"));
            Check(Updater.Plan(c,"v1",new []{b,a}).UsePatches,"old version uses a patch chain");
            Check(Updater.Plan(c,"v1",new []{b,a}).Steps.Select(m=>m.Version).SequenceEqual(new []{"v2","v3"}),"chain applies in forward order");
            Check(!Updater.Plan(c,"unknown",new []{b,a}).UsePatches,"unknown baseline falls back to full build");
            Check(!Updater.Plan(c,"v1",new Manifest[0]).UsePatches,"missing chain falls back to full build");
            Check(Updater.Plan(c,"v3",new Manifest[0]).Bytes==0,"current version needs no download");
            var expensive=Json.Read<Manifest>(Json.Write(c));expensive.Patch.Bytes=expensive.Full.Bytes+1;
            Check(!Updater.Plan(expensive,"v2",new []{b,a}).UsePatches,"full build is chosen when cheaper than patches");
            Reject(()=>Updater.SafePath(root,"../escape.exe"),"reject parent traversal");
            Reject(()=>Updater.SafePath(root,"C:/escape.exe"),"reject drive escape");
            Reject(()=>Updater.SafePath(root,"folder\\escape.exe"),"reject Windows path injection");
            string badZip=Path.Combine(fixtures,"bad.zip");
            using(var zip=ZipFile.Open(badZip,ZipArchiveMode.Create)){zip.CreateEntry("../escape.exe");}
            Reject(()=>Updater.ExtractZip(badZip,Path.Combine(fixtures,"extract"),CancellationToken.None),"reject malicious ZIP before extraction");
            Cache(root,Path.Combine(fixtures,"v1"),a.Full);
            using(var updater=new Updater(root,null)) {
                updater.Install(a,Updater.Plan(a,null,new Manifest[0]),CancellationToken.None).GetAwaiter().GetResult();
                Check(updater.State.Current=="v1","first full installation");
                string firstDirectory=updater.State.CurrentDirectory;
                Cache(root,Path.Combine(fixtures,"v2"),b.Patch);Cache(root,Path.Combine(fixtures,"v3"),c.Patch);
                updater.Install(c,Updater.Plan(c,"v1",new []{b,a}),CancellationToken.None).GetAwaiter().GetResult();
                Check(updater.State.Current=="v3" && updater.State.Previous=="v1","multi-hop update commits only the final version");
                Check(Directory.Exists(updater.VersionPath(firstDirectory)),"previous build remains available");
                Check(Directory.GetDirectories(Path.Combine(root,"versions")).Length==2,"patch chain retains only current and rollback, not intermediate full copies");
                Check(Directory.GetFiles(Path.Combine(root,"downloads")).Length==0,"consumed downloads are removed");
                Updater.VerifyTree(updater.VersionPath(updater.State.CurrentDirectory),c,CancellationToken.None);
                Check(true,"patched game hashes match complete build");
                string prior=updater.State.CurrentDirectory;
                using(var cancelled=new CancellationTokenSource()) {
                    cancelled.Cancel();Reject(()=>updater.Install(b,new UpdatePlan(),cancelled.Token).GetAwaiter().GetResult(),"cancelled install fails safely");
                }
                Check(updater.State.CurrentDirectory==prior,"cancellation leaves active version unchanged");
                updater.Rollback();Check(updater.State.Current=="v1" && !updater.State.AutoUpdate,"rollback restores old version and pauses auto update");
                // A damaged file triggers automatic full-build repair rather than applying a delta to wrong bytes.
                File.AppendAllText(Path.Combine(updater.VersionPath(updater.State.CurrentDirectory),"RobotDuel.exe"),"damage");
                Cache(root,Path.Combine(fixtures,"v3"),c.Full);
                updater.Install(c,Updater.Plan(c,"v1",new []{b,a}),CancellationToken.None).GetAwaiter().GetResult();
                Check(updater.State.Current=="v3","damaged installation automatically uses verified full build");
                string damagedBefore=updater.State.CurrentDirectory;
                Cache(root,Path.Combine(fixtures,"v3"),c.Full);
                updater.Install(c,new UpdatePlan {Bytes=c.Full.Bytes},CancellationToken.None).GetAwaiter().GetResult();
                Check(updater.State.CurrentDirectory!=damagedBefore && updater.State.Current=="v3","repair can reinstall the same release safely");
                var bad=Json.Read<Manifest>(Json.Write(c));bad.SourceUrl=c.SourceUrl;bad.Files[0].Hash=new string('0',64);
                string activeBefore=updater.State.CurrentDirectory;
                Cache(root,Path.Combine(fixtures,"v3"),c.Full);
                Reject(()=>updater.Install(bad,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult(),"target file mismatch rejects an update");
                Check(updater.State.CurrentDirectory==activeBefore,"verification failure leaves active installation unchanged");
                Check(Directory.GetDirectories(Path.Combine(root,"versions")).Length==2,"failed extraction verification leaves no staging or orphan installation");
                string orphan=updater.VersionPath("v0.install-1234abcd");Directory.CreateDirectory(orphan);File.WriteAllText(Path.Combine(orphan,"junk"),"old");
                string saves=Path.Combine(root,"userdata");Directory.CreateDirectory(saves);File.WriteAllText(Path.Combine(saves,"save"),"preserve");
                updater.CleanupUnused();
                Check(!Directory.Exists(orphan) && File.Exists(Path.Combine(saves,"save")),"legacy orphan cleanup preserves saves and active/rollback versions");
                Check(Updater.RequiredSpace(c,c.Full,false)-Updater.RequiredSpace(c,c.Full,true)==c.Full.Bytes,"disk requirement includes uncached download plus output and reserve");
                var oversized=Json.Read<Manifest>(Json.Write(c));oversized.SourceUrl=c.SourceUrl;oversized.Files[0].Bytes=Int64.MaxValue/4;
                Reject(()=>updater.Install(oversized,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult(),"insufficient disk space rejects before downloading or staging");
                Check(updater.State.CurrentDirectory==activeBefore && Directory.GetDirectories(Path.Combine(root,"versions")).Length==2,"space rejection preserves installed and rollback builds");
            }
            string failedRoot=Path.Combine(fixtures,"failed-chain");
            Cache(failedRoot,Path.Combine(fixtures,"v1"),a.Full);
            using(var failed=new Updater(failedRoot,null)) {
                failed.Install(a,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult();
                string original=failed.State.CurrentDirectory;
                var badTarget=Json.Read<Manifest>(Json.Write(c));badTarget.SourceUrl=c.SourceUrl;badTarget.Files[0].Hash=new string('0',64);
                Cache(failedRoot,Path.Combine(fixtures,"v2"),b.Patch);Cache(failedRoot,Path.Combine(fixtures,"v3"),c.Patch);
                Reject(()=>failed.Install(badTarget,Updater.Plan(badTarget,"v1",new[]{b,a}),CancellationToken.None).GetAwaiter().GetResult(),"later hop verification failure is rejected");
                Check(failed.State.CurrentDirectory==original && Directory.GetDirectories(Path.Combine(failedRoot,"versions")).Length==1,"failed multi-hop update removes all intermediates and preserves original game");
                Updater.VerifyTree(failed.VersionPath(original),a,CancellationToken.None);
            }
            using(var cancel=new CancellationTokenSource())
            using(var interrupted=new Updater(failedRoot,(message,percent)=>{if(message=="Applying patch to v3...")cancel.Cancel();})) {
                Cache(failedRoot,Path.Combine(fixtures,"v2"),b.Patch);Cache(failedRoot,Path.Combine(fixtures,"v3"),c.Patch);
                Reject(()=>interrupted.Install(c,Updater.Plan(c,"v1",new[]{b,a}),cancel.Token).GetAwaiter().GetResult(),"cancellation during later patch hop stops safely");
                Check(interrupted.State.Current=="v1" && Directory.GetDirectories(Path.Combine(failedRoot,"versions")).Length==1,"cancelled multi-hop update cleans all temporary game copies");
            }
            using(var reopened=new Updater(root,null))Check(reopened.State.Current=="v3","installed state survives restart");
            string branch="feature/menu-war-audio";
            var p1=Load(Path.Combine(fixtures,"p1"));var p2=Load(Path.Combine(fixtures,"p2"));
            Check(Branches.Id(branch)=="branch-"+Updater.HashFile(Path.Combine(fixtures,"branch-name.txt")).Substring(0,16),"publisher and launcher agree on branch identifier");
            Check(Branches.InstallRoot(root,"main")==root,"Main keeps the legacy installation directory");
            Check(Branches.InstallRoot(root,branch)!=Branches.InstallRoot(root,branch.ToUpperInvariant()),"case-distinct branches have distinct folders");
            Reject(()=>Branches.Validate("feature/../../escape"),"reject branch path traversal");
            Reject(()=>Branches.Validate("feature/x.lock"),"reject invalid Git branch suffix");
            Branches.SaveSelected(root,branch);Check(Branches.Selected(root)==branch,"selected branch persists across restarts");
            Branches.SaveSelected(root,"main");Check(Branches.Selected(root)=="main","switching back to Main persists atomically");
            var published=PreviewRelease(branch,p2.Version,2);var older=PreviewRelease(branch,p1.Version,1);
            var draft=PreviewRelease("feature/draft","preview-"+Branches.Id("feature/draft")+"-1",3);draft.Draft=true;
            var spoof=PreviewRelease("feature/spoof","wrong-tag",4);
            var external=PreviewRelease("feature/external","preview-"+Branches.Id("feature/external")+"-1",5);external.Assets[0].Url="https://example.com/release-manifest.json";
            var catalog=Branches.Catalog(new [] {older,published,draft,spoof,external,new Release {Tag="stable",Body=Branches.Marker("feature/stable")}});
            Check(catalog.Count==2 && catalog[0].Branch=="main" && catalog[1].Version==p2.Version,"catalog picks newest published preview and excludes drafts, stable and spoofed metadata");
            using(var preview=new Updater(root,null,branch)) {
                Check(!preview.State.AutoUpdate && preview.State.Current==null,"preview starts uninstalled with auto update off");
                Cache(preview.Root,Path.Combine(fixtures,"p1"),p1.Full);
                preview.Install(p1,Updater.Plan(p1,null,new Manifest[0]),CancellationToken.None).GetAwaiter().GetResult();
                Cache(preview.Root,Path.Combine(fixtures,"p2"),p2.Patch);
                preview.Install(p2,Updater.Plan(p2,p1.Version,new []{p1}),CancellationToken.None).GetAwaiter().GetResult();
                Check(preview.State.Current==p2.Version && preview.State.Previous==p1.Version,"same-branch binary patch update succeeds");
                Check(preview.PlayCommand().Arguments.Contains(Path.Combine(preview.Root,"userdata")),"preview play uses its own Unreal user directory");
                preview.Rollback();Check(preview.State.Current==p1.Version,"preview has independent rollback history");
                Reject(()=>preview.Install(c,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult(),"preview refuses stable manifest");
                Reject(()=>preview.MakePlan(c,CancellationToken.None).GetAwaiter().GetResult(),"preview refuses cross-branch planning");
            }
            using(var stable=new Updater(root,null)) {
                Check(stable.State.Current=="v3","preview install, update and rollback leave Main unchanged");
                Check(stable.PlayCommand().Arguments=="","Main preserves existing Unreal save location");
                Reject(()=>stable.Install(p2,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult(),"Main refuses preview manifest");
            }
            Check(Branches.InstalledChoices(root).Single().Branch==branch,"installed preview remains selectable without GitHub");
            var crossed=Json.Read<Manifest>(Json.Write(b));crossed.Branch=branch;
            Check(!Updater.Plan(c,"v1",new []{crossed,a}).UsePatches,"planner never crosses branch history");
            var feed=new Feed();string api="https://api.github.com/repos/"+Updater.Repository+"/releases";
            feed.Responses[api+"?per_page=100&page=1"]=Json.Write(new [] {published,older,draft,external});
            feed.Responses[api+"/latest"]=Json.Write(published);
            feed.Responses[p2.SourceUrl]=Json.Write(p2);
            using(var network=new Updater(root,null,branch,feed)) {
                Check(network.Channels(CancellationToken.None).GetAwaiter().GetResult().Count==2,"GitHub catalog retrieval filters previews");
                Check(network.Latest(CancellationToken.None).GetAwaiter().GetResult().Commit==p2.Commit,"selected branch retrieves its own manifest");
                feed.Responses[p2.SourceUrl]=Json.Write(c);
                Reject(()=>network.Latest(CancellationToken.None).GetAwaiter().GetResult(),"mislabeled preview asset cannot install a different branch");
            }
            var stableFeed=new Feed();stableFeed.Responses[api+"/latest"]=Json.Write(published);
            using(var network=new Updater(root,null,"main",stableFeed))Reject(()=>network.Latest(CancellationToken.None).GetAwaiter().GetResult(),"Main refuses a prerelease even if returned by latest endpoint");
            Console.WriteLine("LAUNCHER_TESTS_COMPLETE passed="+checks);return 0;
        }catch(Exception ex){Console.Error.WriteLine(ex);return 1;}
    }
}
