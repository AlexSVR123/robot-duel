using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.Serialization;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace RobotDuelLauncher {
    public class BranchChoice {
        public string Branch;
        public string ManifestUrl;
        public string Version;
        public override string ToString() {return Branch == "main" ? "Main — stable" : Branch+" — test build";}
    }
    [DataContract] public class LauncherSettings {
        [DataMember(Name="selectedBranch")] public string SelectedBranch="main";
    }
    public static class Branches {
        public static string Of(string branch) {return Validate(String.IsNullOrEmpty(branch) ? "main" : branch);}
        public static string Validate(string branch) {
            if(branch == null || !Regex.IsMatch(branch,@"\A[A-Za-z0-9][A-Za-z0-9._/-]{0,199}\z") ||
               branch.Contains("..") || branch.Split('/').Any(p => p.Length==0 || p.StartsWith(".") || p.EndsWith(".") || p.EndsWith(".lock",StringComparison.OrdinalIgnoreCase)))
                throw new InvalidDataException("Invalid branch name.");
            return branch;
        }
        public static string Id(string branch) {
            Validate(branch);
            if(branch == "main") return "main";
            using(var hash=SHA256.Create())
                return "branch-"+BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(branch))).Replace("-","").ToLowerInvariant().Substring(0,16);
        }
        public static string InstallRoot(string root,string branch) {
            return Validate(branch)=="main" ? Path.GetFullPath(root) : Path.Combine(Path.GetFullPath(root),"channels",Id(branch));
        }
        public static string Marker(string branch) {return "<!-- robotduel-branch: "+Validate(branch)+" -->";}
        public static List<BranchChoice> Catalog(IEnumerable<Release> releases) {
            var result=new List<BranchChoice> {new BranchChoice {Branch="main"}};
            var seen=new HashSet<string>(StringComparer.Ordinal) {"main"};
            foreach(var release in releases.Where(r=>r!=null).OrderByDescending(r => r.PublishedAt,StringComparer.Ordinal).ThenByDescending(r => r.Id)) {
                if(release.Draft || !release.Prerelease) continue;
                var marker=Regex.Match(release.Body ?? "",@"(?m)^<!-- robotduel-branch: ([A-Za-z0-9][A-Za-z0-9._/-]{0,199}) -->\r?$");
                if(!marker.Success) continue;
                string branch=marker.Groups[1].Value;
                try {Validate(branch);} catch(InvalidDataException) {continue;}
                if(branch=="main" || release.Tag==null || !release.Tag.StartsWith("preview-"+Id(branch)+"-",StringComparison.Ordinal)) continue;
                var asset=(release.Assets ?? new List<ReleaseAsset>()).FirstOrDefault(a => a!=null && a.Name=="release-manifest.json");
                string expected=Updater.ReleasePrefix+release.Tag+"/release-manifest.json";
                if(asset==null || asset.Url!=expected || !seen.Add(branch)) continue;
                result.Add(new BranchChoice {Branch=branch,ManifestUrl=asset.Url,Version=release.Tag});
            }
            return result.Take(1).Concat(result.Skip(1).OrderBy(c => c.Branch,StringComparer.Ordinal)).ToList();
        }
        public static string Selected(string root) {
            string path=Path.Combine(root,"launcher-settings.json");
            try {var settings=File.Exists(path) ? Json.Read<LauncherSettings>(File.ReadAllText(path)) : null;return settings==null ? "main" : Of(settings.SelectedBranch);}
            catch(SerializationException) {return "main";}
            catch(InvalidDataException) {return "main";}
            catch(IOException) {return "main";}
        }
        public static void SaveSelected(string root,string branch) {
            Directory.CreateDirectory(root);
            string path=Path.Combine(root,"launcher-settings.json"),next=path+".next";
            File.WriteAllText(next,Json.Write(new LauncherSettings {SelectedBranch=Validate(branch)}),new UTF8Encoding(false));
            if(File.Exists(path)) File.Replace(next,path,path+".backup"); else File.Move(next,path);
        }
        public static List<BranchChoice> InstalledChoices(string root) {
            var result=new List<BranchChoice>();
            string channels=Path.Combine(root,"channels");
            if(!Directory.Exists(channels)) return result;
            foreach(string directory in Directory.GetDirectories(channels)) {
                if((File.GetAttributes(directory)&FileAttributes.ReparsePoint)!=0) continue;
                string state=Path.Combine(directory,"state.json");
                try {
                    if(!File.Exists(state)) continue;
                    var installed=Json.Read<Installed>(File.ReadAllText(state));
                    if(installed==null)continue;
                    string branch=Of(installed.Branch);
                    if(branch!="main" && Path.GetFileName(directory)==Id(branch) && installed.Current!=null)
                        result.Add(new BranchChoice {Branch=branch});
                } catch(SerializationException) {} catch(InvalidDataException) {} catch(IOException) {}
            }
            return result;
        }
    }
    public partial class Updater {
        void CheckBranch(Manifest manifest) {
            if(manifest==null || Branches.Of(manifest.Branch)!=Branch)
                throw new InvalidDataException("This build belongs to a different branch. Refresh the selected branch.");
        }
        public async Task<List<BranchChoice>> Channels(CancellationToken ct) {
            var releases=new List<Release>();
            for(int page=1;page<=5;page++) {
                using(var response=await http.GetAsync("https://api.github.com/repos/"+Repository+"/releases?per_page=100&page="+page,ct)) {
                    response.EnsureSuccessStatusCode();
                    string text=await response.Content.ReadAsStringAsync();
                    if(text.Length>8*1024*1024) throw new InvalidDataException("Release catalog is too large.");
                    var batch=Json.Read<List<Release>>(text);
                    if(batch==null)throw new InvalidDataException("Invalid release catalog.");
                    releases.AddRange(batch);
                    if(batch.Count<100) break;
                }
            }
            return Branches.Catalog(releases);
        }
    }
}
