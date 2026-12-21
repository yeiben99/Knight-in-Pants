using System;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;

sealed partial class Launcher {
    sealed class Cover : IDisposable {
        internal Bitmap Title, Hero, Partner, Detail;
        static readonly string[] checksums={
            "81f90359dcb70f86b67a1940d5ea19ac4c6eae7180ea51171b93c0753acf7fd2",
            "9a61531ad521e7bf7d4a3aebe806d100906ba1ea38d338303e984e408dd7f2b2"
        };
        internal static Cover Read(int slot,string path) {
            if(!File.Exists(path))return null;
            using(var file=File.OpenRead(path))
            using(var zip=new ZipArchive(file,ZipArchiveMode.Read))
            using(var bytes=new MemoryStream()){
                var title=zip.Entries.FirstOrDefault(e=>e.Name=="title.png" &&
                    (e.FullName=="title.png" || (e.FullName.StartsWith("Payload/") && e.FullName.Split('/').Length==3)));
                if(title==null)return null;
                string prefix=title.FullName.Substring(0,title.FullName.Length-title.Name.Length);
                var names=new[]{"title.png","player1.png","player2.png",slot==0?"interface.bmp":"worldmap.png"};
                var offsets=new int[5];
                for(int i=0;i<names.Length;i++){
                    var entry=zip.GetEntry(prefix+names[i]);
                    if(entry==null||entry.Length>100000)return null;
                    using(var input=entry.Open())input.CopyTo(bytes);
                    offsets[i+1]=(int)bytes.Length;
                }
                bytes.Position=0;
                using(var hash=SHA256.Create())
                    if(BitConverter.ToString(hash.ComputeHash(bytes)).Replace("-","").ToLowerInvariant()!=checksums[slot])return null;
                var images=new Bitmap[4];
                for(int i=0;i<images.Length;i++)
                    using(var slice=new MemoryStream(bytes.GetBuffer(),offsets[i],offsets[i+1]-offsets[i]))
                    using(var original=new Bitmap(slice))images[i]=new Bitmap(original);
                return new Cover{Title=images[0],Hero=images[1],Partner=images[2],Detail=images[3]};
            }
        }
        public void Dispose(){
            Title.Dispose(); Hero.Dispose(); Partner.Dispose(); Detail.Dispose();
        }
    }

    readonly Cover[] covers=new Cover[2];
    void LoadCover(int slot,string ipa){
        if(covers[slot]!=null)return;
        try{
            covers[slot]=Cover.Read(slot,ipa);
        }catch(IOException){}catch(InvalidDataException){}catch(UnauthorizedAccessException){}
    }
    void InitCovers(){
        for(int i=0;i<2;i++){
            if(Installed(i))LoadCover(i,Path.Combine(Builder.Home,"PC",i==0?"data1":"data","launcher.zip"));
            if(previous[i]!=null)LoadCover(i,previous[i]);
        }
        Disposed+=(s,e)=>{foreach(var cover in covers)if(cover!=null)cover.Dispose();};
    }
}
