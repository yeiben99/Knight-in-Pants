using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;

internal static partial class Builder {
    // Slot 2 is an artwork provider, never a playable engine or an installed-mask bit.
    static string[] Names(){
        var names=new List<string>{"title","op-txt","ed-txt","msg_box"};
        for(int i=0;i<6;i++)names.Add("custom_txt_0"+i);
        for(int g=0;g<=6;g++)for(int i=0;i<(g==0?10:3);i++)names.Add("helpmsg"+g+"_"+i);
        names.Sort(StringComparer.Ordinal);
        return names.ToArray();
    }
    static readonly string[] jpNames=Names();
    static string CheckJapaneseArt(ZipArchive zip, ZipArchiveEntry entry){
        string root=entry.FullName.Substring(0,entry.FullName.LastIndexOf('/')+1);
        using(var all=new MemoryStream()){
            foreach(string name in jpNames){
                var item=zip.GetEntry(root+name+".png");
                if(item==null || item.Length>65536)throw new InvalidDataException("Missing Japanese artwork: "+name);
                using(var input=item.Open())input.CopyTo(all);
            }
            all.Position=0;
            if(Hash(all)!="f776db86dc2228077558fb2596b32465231dc5a2de881c59121c083aa43b7729")
                throw new InvalidDataException("Unsupported Japanese artwork");
        }
        return root;
    }
    static string JapanDir {get{return Path.Combine(Home,"PC","data1","jp-original");}}
    internal static bool JapanCached(){
        return Directory.Exists(JapanDir)&&jpNames.All(name=>File.Exists(Path.Combine(JapanDir,name+"_ja.rgba")));
    }
    internal static bool JapanOn(){return File.Exists(Path.Combine(JapanDir,"enabled"));}
    internal static string FindJapan(string[] previous){
        var dirs=new HashSet<string>(StringComparer.OrdinalIgnoreCase){Root,Home};
        foreach(var p in previous)if(p!=null)dirs.Add(Path.GetDirectoryName(p));
        // Remember only the location. The optional IPA can be moved after import.
        string hint=Path.Combine(Home,"japanese-source.txt");
        var paths=new List<string>();
        try{if(File.Exists(hint))paths.Add(File.ReadAllText(hint).Trim());}
        catch(IOException){}catch(UnauthorizedAccessException){}
        foreach(var dir in dirs){
            try{paths.AddRange(Directory.GetFiles(dir,"*.ipa",SearchOption.TopDirectoryOnly));}
            catch(IOException){}catch(UnauthorizedAccessException){}
        }
        foreach(string p in paths.Distinct(StringComparer.OrdinalIgnoreCase)){
            if(!File.Exists(p)||previous.Contains(p))continue;
            try{if(Detect(p)==2)return p;}
            catch(IOException){}catch(InvalidDataException){}catch(UnauthorizedAccessException){}catch(NotSupportedException){}catch(ArgumentException){}
        }
        return null;
    }
    internal static void ApplyJapan(string ipa,bool enable){
        if(!Ready()||(Installed()&1)==0)throw new InvalidDataException("Gold Knights I USA 1.00.08 required.");
        string marker=Path.Combine(JapanDir,"enabled");
        if(ipa==null){
            if(!enable)File.Delete(marker);
            else if(JapanCached())File.WriteAllText(marker,"1.00.00\n");
            else throw new InvalidDataException("Japanese artwork not installed.");
            return;
        }
        if(Detect(ipa)!=2)throw new InvalidDataException("Gold Knights I Japan 1.00.00 required.");
        // The verified Japanese release stores standard indexed PNGs.
        // Decode those directly with Windows, even after the build tools are gone.
        string tmp=Path.Combine(Home,"PC","data1","jp-"+Guid.NewGuid().ToString("N"));
        string staged=Path.Combine(tmp,"art"),old=Path.Combine(tmp,"old");
        Directory.CreateDirectory(staged);
        try {
            using(var input=File.OpenRead(ipa))
            using(var zip=new ZipArchive(input,ZipArchiveMode.Read)) {
                var app=zip.Entries.Single(e=>e.Length==1799856 && e.FullName.StartsWith("Payload/") &&
                    e.FullName.Split('/').Length==3);
                string root=CheckJapaneseArt(zip,app);
                foreach(var name in jpNames) {
                    using(var raw=zip.GetEntry(root+name+".png").Open())
                    using(var data=new MemoryStream()) {
                        raw.CopyTo(data);
                        data.Position=0;
                        using(var image=new Bitmap(data))
                        using(var output=new BinaryWriter(File.Create(Path.Combine(staged,name+"_ja.rgba")))) {
                            output.Write(image.Width);
                            output.Write(image.Height);
                            for(int y=0;y<image.Height;y++)
                                for(int x=0;x<image.Width;x++) {
                                    Color p=image.GetPixel(x,y);
                                    output.Write(p.R);output.Write(p.G);output.Write(p.B);output.Write(p.A);
                                }
                        }
                    }
                }
            }
            File.WriteAllText(Path.Combine(staged,"enabled"),"1.00.00\n");
            if(Directory.Exists(JapanDir))Directory.Move(JapanDir,old);
            try {Directory.Move(staged,JapanDir);}
            catch {
                if(Directory.Exists(old))Directory.Move(old,JapanDir);
                throw;
            }
        } finally {
            if(!Directory.Exists(old)||Directory.Exists(JapanDir))
                try{Directory.Delete(tmp,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
        File.WriteAllText(Path.Combine(Home,"japanese-source.txt"),ipa);
    }
}

sealed partial class Launcher {
    Button japan;
    string detectedJapan,selectedJapan;
    bool japanCached,japanActive,enableJapan;
    bool JapanChanged {get{return selectedJapan!=null || enableJapan!=japanActive;}}
    bool HasFirst {get{return files[0]!=null||Installed(0);}}
    void InitJapan(){
        japan=Add(Style.Select,ChooseJapan);
        japanCached=Builder.JapanCached();
        enableJapan=japanActive=Builder.JapanOn();
        detectedJapan=Builder.FindJapan(previous);
    }
    void ChooseJapan(){
        problem=Problem.None;
        if(JapanChanged){selectedJapan=null;enableJapan=japanActive;}
        else if(japanActive||japanCached)enableJapan=!japanActive;
        else if(detectedJapan!=null){selectedJapan=detectedJapan;enableJapan=true;}
        else {Pick();return;}
        RefreshUI();
    }
    void JapanButton(){
        japan.Enabled=!busy;
        japan.Text=JapanChanged?T("Cancel","Cancelar","Annuler","Abbrechen","Annulla"):
            japanActive?T("Disable","Desactivar","Désactiver","Deaktivieren","Disattiva"):
            japanCached?T("Enable","Activar","Activer","Aktivieren","Attiva"):
            detectedJapan!=null?T("Use detected IPA","Usar IPA detectada","Utiliser l’IPA","IPA verwenden","Usa IPA rilevata"):
            T("Import JP IPA…","Importar IPA JP…","Importer IPA JP…","JP-IPA laden…","Importa IPA JP…");
        japan.AccessibleName=JapanLabel()+" · "+japan.Text;
        fileTips.SetToolTip(japan,T("Optional original Japanese graphics. Requires Gold Knights I USA.",
          "Gráficos originales japoneses opcionales. Requiere Gold Knights I USA.",
          "Graphismes japonais facultatifs. Nécessite Gold Knights I USA.",
          "Optionale japanische Grafiken. Erfordert Gold Knights I USA.",
          "Grafica giapponese opzionale. Richiede Gold Knights I USA.")+
          (detectedJapan==null?"":"\n"+detectedJapan));
    }
    string JapanLabel(){
        string state=JapanChanged&&!HasFirst?T("Requires I USA","Requiere I USA","Nécessite I USA","I USA nötig","Richiede I USA"):
            JapanChanged?enableJapan?T("Selected","Seleccionada","Sélectionnée","Ausgewählt","Selezionata"):
                T("Will disable","Se desactivará","Désactivation","Wird deaktiviert","Da disattivare"):
            japanActive?T("Enabled","Activos","Activés","Aktiv","Attiva"):
            japanCached?T("Off","Desactivados","Désactivés","Aus","Disattivata"):
            detectedJapan!=null?T("IPA detected","IPA detectada","IPA détectée","IPA gefunden","IPA rilevata"):
            T("Optional","Opcional","Facultatif","Optional","Opzionale");
        return "Gold Knights I  ·  "+T("Japanese artwork","Gráficos japoneses","Graphismes japonais","Japanische Grafik","Grafica giapponese")+"  ·  "+state;
    }
}
