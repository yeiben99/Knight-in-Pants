using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Text;
using System.Net;
using System.Linq;
using System.Diagnostics;
using System.Reflection;

internal static partial class Builder {
    internal static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    static string DataFolder(){
        string local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        string current=Path.Combine(local,"KnightInPants"), previous=Path.Combine(local,"GoldKnightsRecomp");
        // Keep existing installations, including their saves, in place.
        return !Directory.Exists(current) && Directory.Exists(previous) ? previous : current;
    }
    internal static string Home = DataFolder();
    internal static string Game { get { return Path.Combine(Home,"PC","GoldKnights.exe"); } }
    internal static string Log { get { return Path.Combine(Home,"build.log"); } }
    internal static string Source {get {return Directory.Exists(Path.Combine(Root,"source")) ? Path.Combine(Root,"source") : Root;}}
    internal static string Revision {get {return File.ReadAllText(Path.Combine(Source,"revision.txt")).Trim();}}
    static readonly string[] ids = {
        "b7eca479b2192fc0e6d81a7bfce9681706bf6b7620a97bba8757613a78effcab",
        "46ac40e55437c08819bb4e05077b3710df1c02e1f0597429179c7b05d5430742",
        "e69377ac1bf2b0ed59a877d79b25c8695ca8d322f5a7d52c4b440c9fb9870cd5"};
    static string Hash(Stream stream) {
        using (var h=SHA256.Create()) return BitConverter.ToString(h.ComputeHash(stream)).Replace("-","").ToLowerInvariant();
    }
    static string Digest(string path) { using(var stream=File.OpenRead(path)) return Hash(stream); }
    internal static int Detect(string path) {
        using(var input=File.OpenRead(path))
        using(var z=new ZipArchive(input,ZipArchiveMode.Read)) {
            foreach(var entry in z.Entries) {
                if(entry.Length!=605808 && entry.Length!=913904 && entry.Length!=1799856) continue;
                if(!entry.FullName.StartsWith("Payload/") || entry.FullName.Split('/').Length!=3) continue;
                using(var stream=entry.Open()) {
                    int id=Array.IndexOf(ids,Hash(stream));
                    if(id==2)CheckJapaneseArt(z,entry);
                    if(id>=0) return id;
                }
            }
        }
        throw new InvalidDataException("Unsupported IPA. Choose I US 1.00.08, II US 1.00.04 or the optional I JP 1.00.00.");
    }
    static string Inputs {get {return Path.Combine(Home,"sources.txt");}}
    internal static int Installed(){
        int mask;
        string path=Path.Combine(Home,"installed.txt");
        if(File.Exists(path) && int.TryParse(File.ReadAllText(path),out mask) && mask>=1 && mask<=3)return mask;
        return 0;
    }
    internal static bool Ready() {
        string marker=Path.Combine(Home,"revision.txt");
        int mask=Installed();
        var needed=new List<string>{"GoldKnights.exe","SDL3.dll","libusb-1.0.dll"};
        if((mask&1)!=0)needed.AddRange(new[]{"first.dat","data1/title.rgba","data1/title_ja.rgba","data1/makai_01_16bit_44k.wav"});
        if((mask&2)!=0)needed.AddRange(new[]{"game.dat","data/title.rgba","data/makai2_open3b.wav","data/pad-preview.rgba"});
        if(mask==0 || !File.Exists(marker))return false;
        string installed=File.ReadAllText(marker).Trim(), expected=Revision;
        return installed==expected && needed.All(n=>File.Exists(Path.Combine(Home,"PC",n)));
    }
    internal static string[] PreviousInputs(){
        var inputs=new string[2];
        if(File.Exists(Inputs)){
            var prev=File.ReadAllLines(Inputs);
            for(int i=0;i<Math.Min(prev.Length,2);i++)
                if((Installed()&(1<<i))!=0 && File.Exists(prev[i]))
                    try{if(Detect(prev[i])==i)inputs[i]=prev[i];}catch(IOException){}catch(InvalidDataException){}
        }
        return inputs;
    }
    static void CopySource(string src,string dest) {
        Directory.CreateDirectory(dest);
        foreach(var f in Directory.GetFiles(src)) File.Copy(f,Path.Combine(dest,Path.GetFileName(f)));
        foreach(var d in Directory.GetDirectories(src)) {
            string name=Path.GetFileName(d);
            if(name!="__pycache__" && name!="ja1")CopySource(d,Path.Combine(dest,name));
        }
    }
    internal static void Build(string[] files, Action<int,string> progress) {
        Directory.CreateDirectory(Home);
        var current=PreviousInputs();
        int mask=0;
        for(int i=0;i<2;i++){
            if(!String.IsNullOrEmpty(files[i]))current[i]=files[i];
            if(current[i]==null)continue;
            if(Detect(current[i])!=i)throw new InvalidDataException("Incorrect IPA");
            mask|=1<<i;
        }
        if(mask==0)throw new InvalidDataException("Select at least one IPA.");
        if((Installed()&~mask)!=0)
            throw new InvalidDataException("Select the installed game's IPA again to keep it.");
        ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
        string work=Path.Combine(Home,"work",Guid.NewGuid().ToString("N").Substring(0,12));
        Directory.CreateDirectory(work);
        try {
            BuildIn(work,current,mask,progress);
        } finally {
            if(Path.GetDirectoryName(Path.GetFullPath(work))==Path.Combine(Home,"work")) {
                try{Directory.Delete(work,true);}catch(IOException){}catch(UnauthorizedAccessException){}
            }
        }
    }
    static void BuildIn(string work,string[] current,int mask,Action<int,string> progress) {
        string py=Path.Combine(work,"py"), compiler=Path.Combine(work,"cc");
        Tools(py,compiler,progress);
        foreach(string sub in new[]{"tools","src","vendor"}) CopySource(Path.Combine(Source,sub),Path.Combine(work,sub));
        File.Copy(Path.Combine(Source,"build.py"),Path.Combine(work,"build.py"));
        string[] phases={"validate","translate","assets","compile","test"};
        int[] steps={37,41,50,59,94};
        var psi=new ProcessStartInfo(Path.Combine(py,"python.exe"),"-B -X utf8 -u build.py --stage");
        psi.WorkingDirectory=work;
        psi.EnvironmentVariables["GK_IPA1"]=current[0]??"";
        psi.EnvironmentVariables["GK_IPA2"]=current[1]??"";
        psi.EnvironmentVariables["KIP_ALBUMS"]=Path.Combine(Root,"music");
        psi.EnvironmentVariables["MINGW_BIN"]=Path.Combine(compiler,"bin");
        psi.EnvironmentVariables["PATH"]=py+";"+Path.Combine(compiler,"bin")+";"+Environment.SystemDirectory+";"+Environment.GetFolderPath(Environment.SpecialFolder.Windows);
        psi.UseShellExecute=false;
        psi.CreateNoWindow=true;
        psi.RedirectStandardOutput=true;
        psi.RedirectStandardError=true;
        psi.StandardOutputEncoding=psi.StandardErrorEncoding=Encoding.UTF8;
        progress(36,"validate");
        using(var log=new StreamWriter(Log,false,Encoding.UTF8))
        using(var process=new Process{StartInfo=psi}) {
            log.AutoFlush=true;
            DataReceivedEventHandler write=(sender,line)=>{
                if(line.Data==null)return;
                lock(log)log.WriteLine(line.Data);
                for(int i=0;i<5;i++)if(line.Data.StartsWith("["+(i+1)+"/5]"))progress(steps[i],phases[i]);
            };
            process.OutputDataReceived+=write;
            process.ErrorDataReceived+=write;
            process.Start();process.BeginOutputReadLine();process.BeginErrorReadLine();
            process.WaitForExit();
            if(process.ExitCode!=0) throw new Exception("Build failed. See "+Log);
        }
        string dst=Path.Combine(Home,"PC"), built=Path.Combine(work,"PC");
        Directory.CreateDirectory(dst);
        foreach(var path in Directory.GetFiles(built,"*",SearchOption.AllDirectories)) {
            string dest=Path.Combine(dst,path.Substring(built.Length+1));
            Directory.CreateDirectory(Path.GetDirectoryName(dest));
            if(File.Exists(dest))File.Replace(path,dest,null);
            else File.Move(path,dest);
        }
        File.WriteAllLines(Inputs,current);
        File.WriteAllText(Path.Combine(Home,"installed.txt"),mask.ToString());
        File.WriteAllText(Path.Combine(Home,"revision.txt"),Revision);
        progress(100,"ready");
    }
}
