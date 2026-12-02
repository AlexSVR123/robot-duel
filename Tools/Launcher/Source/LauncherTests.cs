using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using RobotDuelLauncher;

class LauncherTests {
    static int checks;
    static void Check(bool ok,string label){if(!ok)throw new Exception("FAIL: "+label);checks++;Console.WriteLine("PASS: "+label);}
    static void Reject(Action action,string label){bool rejected=false;try{action();}catch(Exception){rejected=true;}Check(rejected,label);}
    static Manifest Load(string path){var m=Json.Read<Manifest>(File.ReadAllText(Path.Combine(path,"release-manifest.json")));m.SourceUrl=Updater.ReleasePrefix+m.Version+"/release-manifest.json";return m;}
    static void Cache(string root,string release,Asset asset){Directory.CreateDirectory(Path.Combine(root,"downloads"));File.Copy(Path.Combine(release,asset.Name),Path.Combine(root,"downloads",asset.Hash+".bin"),true);}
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
                updater.Install(c,new UpdatePlan {Bytes=c.Full.Bytes},CancellationToken.None).GetAwaiter().GetResult();
                Check(updater.State.CurrentDirectory!=damagedBefore && updater.State.Current=="v3","repair can reinstall the same release safely");
                var bad=Json.Read<Manifest>(Json.Write(c));bad.SourceUrl=c.SourceUrl;bad.Files[0].Hash=new string('0',64);
                string activeBefore=updater.State.CurrentDirectory;
                Reject(()=>updater.Install(bad,new UpdatePlan(),CancellationToken.None).GetAwaiter().GetResult(),"target file mismatch rejects an update");
                Check(updater.State.CurrentDirectory==activeBefore,"verification failure leaves active installation unchanged");
            }
            using(var reopened=new Updater(root,null))Check(reopened.State.Current=="v3","installed state survives restart");
            Console.WriteLine("LAUNCHER_TESTS_COMPLETE passed="+checks);return 0;
        }catch(Exception ex){Console.Error.WriteLine(ex);return 1;}
    }
}
