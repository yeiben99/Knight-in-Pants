using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.IO.MemoryMappedFiles;
using System.Linq;
using System.Net;
using System.Reflection;

// Only the x64 compiler, the headers used by this project and the link inputs
// are needed. Offsets and hashes refer to the unchanged upstream ZIP.
internal static partial class Builder {
    static string[] Manifest(string name) {
        using(var reader=new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream(name)))
            return reader.ReadToEnd().Split(new[]{'\n','\r'},StringSplitOptions.RemoveEmptyEntries);
    }
    static HttpWebRequest Request(string url) {
        var req=(HttpWebRequest)WebRequest.Create(url);
        req.UserAgent="KnightInPants/1.0";
        req.Timeout=75000;
        req.ReadWriteTimeout=75000;
        return req;
    }
    static void Extract(Stream archive,string target,HashSet<string> required) {
        using(var zip=new ZipArchive(archive,ZipArchiveMode.Read,true)) {
            foreach(var entry in zip.Entries) {
                if(entry.Name.Length==0)continue;
                string file=entry.FullName;
                if(required!=null) {
                    file=file.Substring(file.IndexOf('/')+1);
                    if(!required.Remove(file))continue;
                }
                string dest=Path.GetFullPath(Path.Combine(target,file));
                if(!dest.StartsWith(target+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException(file);
                Directory.CreateDirectory(Path.GetDirectoryName(dest));
                using(var data=entry.Open())
                using(var output=File.Create(dest))data.CopyTo(output);
            }
        }
        if(required!=null && required.Count!=0)
            throw new InvalidDataException("Missing compiler file: "+required.First());
    }
    static void Compiler(string url,string fullHash,string target,Action<int,string> progress) {
        var blocks=Manifest("compiler.ranges");
        long total=blocks.Sum(line=>long.Parse(line.Split(' ')[1]));
        var last=blocks.Last().Split(' ');
        long size=long.Parse(last[0])+long.Parse(last[1]), done=0;
        // The ZIP directory references absolute offsets. Only touch pages for
        // the pinned ranges, including the directory itself.
        using(var map=MemoryMappedFile.CreateNew(null,size)) {
            foreach(string block in blocks) {
                string[] fields=block.Split(' ');
                long offset=long.Parse(fields[0]), count=long.Parse(fields[1]);
                string sha=fields[2];
                var req=Request(url);
                req.AddRange(offset,offset+count-1);
                using(var response=(HttpWebResponse)req.GetResponse()) {
                    bool full=response.StatusCode==HttpStatusCode.OK;
                    if(full) {
                        // Some proxies ignore Range. Verify the complete ZIP instead.
                        offset=done=0;count=total=size;sha=fullHash;
                    } else if(response.StatusCode!=HttpStatusCode.PartialContent ||
                        response.Headers["Content-Range"]!="bytes "+offset+"-"+(offset+count-1)+"/"+size)
                        throw new InvalidDataException("Unexpected compiler download range.");
                    using(var view=map.CreateViewStream(offset,count))
                    using(var input=response.GetResponseStream()) {
                        var buffer=new byte[131072];
                        int n;
                        long lastUpdate=0;
                        while((n=input.Read(buffer,0,buffer.Length))>0) {
                            view.Write(buffer,0,n);
                            if(view.Position-lastUpdate>1000000) {
                                lastUpdate=view.Position;
                                progress(5+(int)(23*(done+lastUpdate)/total),"LLVM-MinGW   "+((done+lastUpdate)/1000000)+" MB");
                            }
                        }
                        if(view.Position!=count)throw new EndOfStreamException("Incomplete compiler download");
                        view.Position=0;
                        if(Hash(view)!=sha)throw new InvalidDataException("Compiler SHA-256 mismatch.");
                    }
                    done+=count;
                    if(full)break;
                }
            }
            using(var archive=map.CreateViewStream(0,size,MemoryMappedFileAccess.Read))
                Extract(archive,target,new HashSet<string>(Manifest("compiler.files")));
        }
    }
    static void Tools(string py,string compiler,Action<int,string> progress) {
        int step=0;
        foreach(string line in Manifest("dependencies.lock")) {
            string[] row=line.Split('|');
            string name=row[0],url=row[1],sha=row[2];
            string cached=Path.Combine(Home,"downloads",name+".zip");
            bool cc=name=="compiler";
            progress(step+1,cc?"LLVM-MinGW":name);
            step+=cc?23:4;
            if(File.Exists(cached) && Digest(cached)==sha) {
                using(var input=File.OpenRead(cached))
                    Extract(input,cc?compiler:py,cc?new HashSet<string>(Manifest("compiler.files")):null);
            } else if(cc) {
                Compiler(url,sha,compiler,progress);
            } else {
                using(var stream=new MemoryStream()) {
                    using(var response=Request(url).GetResponse())
                    using(var input=response.GetResponseStream())input.CopyTo(stream);
                    stream.Position=0;
                    if(Hash(stream)!=sha)throw new InvalidDataException("SHA-256 mismatch: "+name);
                    stream.Position=0;
                    Extract(stream,py,null);
                }
            }
        }
    }
}
