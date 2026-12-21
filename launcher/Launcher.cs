using System;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using System.Threading;
using System.Threading.Tasks;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;

[assembly: System.Reflection.AssemblyProduct("Knight in Pants")]
[assembly: System.Reflection.AssemblyTitle("Knight in Pants")]
[assembly: System.Reflection.AssemblyCompany("yeiben99")]
[assembly: System.Reflection.AssemblyDescription("Knight in Pants launcher by yeiben99")]
[assembly: System.Reflection.AssemblyVersion("0.1.0.0")]
sealed partial class Launcher : Form {
    int installedMask=Builder.Installed();
    string[] previous=Builder.PreviousInputs();
    bool Installed(int i){return (installedMask & (1<<i))!=0;}
    bool NeedsSource(int i){return Installed(i)&&previous[i]==null&&files[i]==null;}
    bool CanBuild(){return files.Any(p=>p!=null)&&!NeedsSource(0)&&!NeedsSource(1);}
    readonly string[] files=new string[2];
    readonly ToolTip fileTips=new ToolTip { AutoPopDelay=15000, InitialDelay=250 };
    Button[] browse=new Button[2];
    Button action,language,folder;
    string phase="";
    enum Problem { None, InvalidFile, Build }
    Problem problem;
    int percent;
    bool busy,ready;
    static readonly string[] codes={"en","es","fr","de","it"};
    static readonly string[] names={"English","Español","Français","Deutsch","Italiano"};
    static string LanguagePath { get {return Path.Combine(Builder.Home,"launcher-language.txt");} }
    static int ReadLanguage() {
        try {
            if(File.Exists(LanguagePath))return Math.Max(0,Array.IndexOf(codes,File.ReadAllText(LanguagePath).Trim()));
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return 0;
    }
    int lang;
    string T(string en,string es,string fr,string de,string it){
        switch(lang){case 1:return es; case 2:return fr; case 3:return de; case 4:return it; default:return en;}
    }
    void ShowLanguages(){
        var menu=new ContextMenuStrip{ShowImageMargin=false,ShowCheckMargin=true,Font=language.Font};
        for(int i=0;i<names.Length;i++){
            int index=i;
            var option=new ToolStripMenuItem(names[i]){Checked=lang==i};
            option.Click+=(sender,e)=>SelectLanguage(index);
            menu.Items.Add(option);
        }
        menu.Closed+=(sender,e)=>BeginInvoke((Action)(()=>menu.Dispose()));
        menu.Show(language,0,language.Height);
    }
    void SelectLanguage(int index){
        lang=index;
        RefreshUI();
        try{
            Directory.CreateDirectory(Builder.Home);
            File.WriteAllText(LanguagePath,codes[lang]);
        }catch(Exception e){Report(e);}
    }
    string Status(string s){
        switch(s) {
        case "validate":return T("Checking IPA files","Verificando las IPA","Vérification des IPA","IPA-Dateien werden geprüft","Verifica dei file IPA");
        case "translate":return T("Translating ARM code to C++","Traduciendo código ARM a C++","Traduction du code ARM en C++","ARM-Code wird in C++ übersetzt","Traduzione del codice ARM in C++");
        case "assets":return T("Preparing graphics and audio","Preparando gráficos y audio","Préparation des graphismes et du son","Grafik und Ton werden vorbereitet","Preparazione di grafica e audio");
        case "compile":return T("Building for Windows x64","Compilando para Windows x64","Compilation pour Windows x64","Kompilierung für Windows x64","Compilazione per Windows x64");
        case "test":return T("Testing the build","Probando la compilación","Test de la compilation","Installation wird getestet","Test della compilazione");
        case "ready":return T("Build complete","Compilación terminada","Compilation terminée","Kompilierung abgeschlossen","Compilazione completata");
        default:return T("Preparing tools","Preparando herramientas","Préparation des outils","Tools werden vorbereitet","Preparazione degli strumenti")+"   ·   "+s;
        }
    }
    public Launcher(int initialLanguage) {
        lang=initialLanguage;
        Text="Knight in Pants  ·  yeiben99";
        AutoScaleMode=AutoScaleMode.None;
        FormBorderStyle=FormBorderStyle.Sizable;
        StartPosition=FormStartPosition.CenterScreen;
        ResizeRedraw=true;
        BackColor=Ink;DoubleBuffered=true;
        var work=Screen.FromPoint(Cursor.Position).WorkingArea.Size;
        using(var g=Graphics.FromHwnd(IntPtr.Zero))ClientSize=WindowSize(work,g.DpiX);
        MinimumSize=new Size(Math.Min(800,Width),Math.Min(595,Height));
        Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        AllowDrop=true;
        DragEnter+=(s,e)=>{if(!busy&&e.Data.GetDataPresent(DataFormats.FileDrop)) e.Effect=DragDropEffects.Copy;};
        DragDrop+=(s,e)=>{if(!busy)Import((string[])e.Data.GetData(DataFormats.FileDrop));};
        for(int i=0;i<2;++i)browse[i]=Add(Style.Select,Pick);
        InitCovers();
        InitJapan();
        language=Add(Style.Plain,ShowLanguages);
        action=Add(Style.Main,Go);
        folder=Add(Style.Plain,()=>{
            Directory.CreateDirectory(Builder.Home);Process.Start("explorer.exe","\""+Builder.Home+"\"");
        });
        LayoutScreen();
        Disposed+=(s,e)=>fileTips.Dispose();
        FormClosing+=(s,e)=>{if(busy)e.Cancel=true;};
        ready=Builder.Ready();
        if(!ready)Array.Copy(previous,files,2);
        RefreshUI();
    }
    enum Slot { Missing, Installed, Selected, NeedsFile, Rebuild, Building }
    Slot SlotState(int i){
        if(busy && CanBuild() && (files[i]!=null || Installed(i)))return Slot.Building;
        if(NeedsSource(i) && (!ready || files.Any(p=>p!=null)))return Slot.NeedsFile;
        if(files[i]!=null)return Installed(i) ? Slot.Rebuild : Slot.Selected;
        return Installed(i)&&ready ? Slot.Installed : Slot.Missing;
    }
    string SlotLabel(Slot state){
        switch(state){
        case Slot.Installed:return T("Installed","Instalado","Installé","Installiert","Installato");
        case Slot.Selected:return T("IPA selected","IPA seleccionada","IPA sélectionnée","IPA ausgewählt","IPA selezionata");
        case Slot.NeedsFile:return T("IPA required","Falta la IPA","IPA requise","IPA erforderlich","IPA richiesta");
        case Slot.Rebuild:return T("Ready to rebuild","Listo para recompilar","Prêt à recompiler","Neu kompilieren","Pronto per ricompilare");
        case Slot.Building:return T("Building…","Compilando…","Compilation…","Kompiliere…","Compilazione…");
        default:return T("Not installed","Sin instalar","Non installé","Nicht installiert","Non installato");
        }
    }
    string IpaRequirement(int i){
        string version=i==0?"1.00.08":"1.00.04";
        return "iOS (.ipa)   ·   USA   ·   "+T("Version","Versión","Version","Version","Versione")+" "+version;
    }
    void RefreshUI(){
        JapanButton();
        language.Text=names[lang]+"   ▾";
        language.AccessibleName=T("Language","Idioma","Langue","Sprache","Lingua")+" · "+names[lang];
        folder.Text=T("Open folder","Abrir carpeta","Ouvrir le dossier","Ordner öffnen","Apri cartella");
        for(int i=0;i<2;++i){
            Slot status=SlotState(i);
            browse[i].Text=files[i]!=null || status==Slot.Installed ?
                T("Change IPA…","Cambiar IPA…","Changer d’IPA…","IPA wechseln…","Cambia IPA…"):
                T("Choose IPA…","Elegir IPA…","Choisir une IPA…","IPA auswählen…","Scegli IPA…");
            browse[i].AccessibleName=(i==0?"Gold Knights I":"Gold Knights II")+" · "+SlotLabel(status)+" · "+browse[i].Text;
            string tip=(i==0?"Gold Knights I":"Gold Knights II")+"   ·   "+IpaRequirement(i);
            fileTips.SetToolTip(browse[i],tip);
            browse[i].AccessibleDescription=tip;
            browse[i].Enabled=!busy;
        }
        bool can=CanBuild();
        action.Enabled=!busy&&(can||(ready&&files.All(p=>p==null)));
        action.Text=busy?SlotLabel(Slot.Building):files.Any(p=>p!=null)||!ready?T("Build and play","Compilar y jugar","Compiler et jouer","Kompilieren und spielen","Compila e gioca"):T("Play","Jugar","Jouer","Spielen","Gioca");

        if(!busy && ready && JapanChanged && HasFirst && !can)
            action.Text=T("Apply and play","Aplicar y jugar","Appliquer et jouer","Anwenden und spielen","Applica e gioca");
        AcceptButton=action.Enabled?action:null;
        Invalidate();
    }
    void Pick(){
        using(var d=new OpenFileDialog{Filter="iOS (*.ipa)|*.ipa",Multiselect=true,Title=T("Select IPA files","Selecciona las IPA","Sélectionnez les IPA","IPA-Dateien auswählen","Scegli i file IPA")})
            if(d.ShowDialog()==DialogResult.OK)Import(d.FileNames);
    }
    void Import(string[] paths) {
        problem=Problem.None;
        foreach(var p in paths){
            try {
                int i=Builder.Detect(p);
                if(i==2){selectedJapan=detectedJapan=Path.GetFullPath(p);enableJapan=true;}
                else {files[i]=Path.GetFullPath(p);LoadCover(i,files[i]);}
            } catch(Exception) {
                problem=Problem.InvalidFile;
            }
        }
        if(detectedJapan==null && !japanCached && files[0]!=null)
            detectedJapan=Builder.FindJapan(files);
        RefreshUI();
    }
    void Progress(int n,string s){
        BeginInvoke((Action)(()=>{percent=n;phase=s;Invalidate();}));
    }
    async void Go(){
        if(busy)return;
        if(CanBuild() || (ready && JapanChanged && HasFirst)){
            busy=true; problem=Problem.None;phase="validate";percent=0;RefreshUI();
            try{
                if(CanBuild()){
                    await Task.Run(()=>Builder.Build(files,Progress));
                    installedMask=Builder.Installed();
                    previous=Builder.PreviousInputs();
                    Array.Clear(files,0,files.Length);
                }
                ready=Builder.Ready();
                if(!ready)throw new IOException("Build incomplete");
                if(JapanChanged && (Builder.Installed()&1)!=0){
                    phase="assets";Invalidate();
                    await Task.Run(()=>Builder.ApplyJapan(selectedJapan,enableJapan));
                }
            }catch(Exception e){
                problem=Problem.Build;
                Report(e);return;
            }finally{busy=false;RefreshUI();}
        }
        if(ready){Hide();try{Play(lang);}catch(Exception e){Report(e);}Close();}
    }
    static void Play(int selectedLanguage){
        var start=new ProcessStartInfo(Builder.Game){WorkingDirectory=Path.GetDirectoryName(Builder.Game),UseShellExecute=false};
        start.EnvironmentVariables["KIP_LANGUAGE"]=codes[selectedLanguage];
        using(var p=Process.Start(start)) {
            p.WaitForExit();
            if(p.ExitCode!=0)throw new Exception("Knight in Pants exited ("+p.ExitCode+"). "+Path.Combine(Builder.Home,"PC","error.log"));
        }
    }
    static void Report(Exception e){
        try {
            Directory.CreateDirectory(Builder.Home);
            File.WriteAllText(Path.Combine(Builder.Home,"launcher.log"),e.ToString());
        }catch{}
        MessageBox.Show(e.Message,"Knight in Pants",MessageBoxButtons.OK,MessageBoxIcon.Error);
    }
    protected override void OnPaint(PaintEventArgs e) {
        var g=e.Graphics;
        Scene(g);
        var instruction=T("Choose or drop one or both IPA files","Elige o arrastra una o las dos IPA","Choisissez ou déposez un ou deux fichiers IPA","Eine oder beide IPA-Dateien auswählen oder hier ablegen","Scegli o trascina uno o entrambi i file IPA");
        if(busy)instruction=Status(phase);
        else if((!ready||files.Any(p=>p!=null))&&(NeedsSource(0)||NeedsSource(1)))
            instruction=T("Locate the missing IPA","Localiza la IPA que falta","Retrouvez l’IPA manquante","Fehlende IPA auswählen","Trova l’IPA mancante");
        else if(CanBuild())instruction=T("Ready to build","Todo listo para compilar","Prêt à compiler","Bereit zum Kompilieren","Pronto per la compilazione");
        else if(ready)instruction=installedMask==3 ?
            T("Both games ready to play","Los dos juegos están listos","Les deux jeux sont prêts","Beide Spiele sind bereit","Entrambi i giochi sono pronti"):
            T("Play now or add the other game","Juega ahora o añade el otro juego","Jouez ou ajoutez le second jeu","Jetzt spielen oder zweites Spiel hinzufügen","Gioca o aggiungi l’altro gioco");
        if(!busy && JapanChanged && !HasFirst)
            instruction=T("Japanese artwork requires Gold Knights I USA","Los gráficos japoneses requieren Gold Knights I USA","Graphismes japonais pour Gold Knights I USA","Japanische Grafik erfordert Gold Knights I USA","La grafica giapponese richiede Gold Knights I USA");
        Caption(g,instruction,Box(36,77,1008,45),23,Paper,false);
        Caption(g,JapanLabel(),Box(42,603,690,46),20,JapanChanged?Pending:japanActive?Ready:Muted);
        string info=T("About 89 MB per build. Tools are removed afterwards.","Unos 89 MB por compilación. Las herramientas se eliminan al terminar.","Environ 89 Mo par compilation. Les outils sont ensuite supprimés.","Ca. 89 MB pro Build. Die Werkzeuge werden danach entfernt.","Circa 89 MB per compilazione. Gli strumenti vengono poi rimossi.");
        if(ready && files.All(p=>p==null))info=T("Your saves and settings are kept when adding a game.","Al añadir un juego se conservan tus partidas y ajustes.","Vos sauvegardes et réglages seront conservés.","Spielstände und Einstellungen bleiben erhalten.","I salvataggi e le impostazioni verranno mantenuti.");
        if(ready && installedMask==3 && !files.Any(p=>p!=null))
            info=T("Choose a game after pressing Play.","Pulsa Jugar para elegir una entrega.","Appuyez sur Jouer pour choisir un jeu.","Wähle nach dem Start ein Spiel aus.","Premi Gioca per scegliere un titolo.");
        if(JapanChanged && enableJapan && HasFirst)
            info=T("Select 日本語 in Game I options to see the artwork.","Elige 日本語 en las opciones del I para ver los gráficos.","Choisissez 日本語 dans les options du I pour voir les graphismes.","Wähle 日本語 in den Optionen von Spiel I für die Grafik.","Seleziona 日本語 nelle opzioni del gioco I per vedere la grafica.");
        if((!ready||files.Any(p=>p!=null))&&(NeedsSource(0)||NeedsSource(1)))
            info=T("Select the installed game's IPA again to include it.","Selecciona de nuevo la IPA del juego instalado para conservarlo.","Resélectionnez l’IPA du jeu installé pour le conserver.","IPA des installierten Spiels erneut auswählen.","Seleziona di nuovo l’IPA del gioco installato per mantenerlo.");
        if(problem==Problem.Build)info=T("Setup failed. See the log in the data folder.","Error al preparar el juego. Consulta el registro en la carpeta de datos.","Échec de l’installation. Consultez le journal dans le dossier des données.","Installation fehlgeschlagen. Siehe Protokoll im Datenordner.","Installazione non riuscita. Consulta il registro nella cartella dati.");
        if(problem==Problem.InvalidFile)
            info=T("Unsupported IPA. Expected","IPA incompatible. Se admite","IPA incompatible. Versions","Inkompatible IPA. Versionen","IPA non compatibile. Versioni")+" · I USA 1.00.08 / II USA 1.00.04 / I JP 1.00.00";
        Caption(g,busy?percent+" %":info,Box(33,656,1014,58),20,problem!=Problem.None?Red:Muted,false,true);
    }
    [STAThread] static int Main(string[] args) {
        EnableDpi();
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        bool cli=args.Length>=3 && args.Length<=5 && args[0]=="--build";
        try {
            if(args.Length>=2&&args[0]=="--preview"){
                string profile=args.FirstOrDefault(x=>x.StartsWith("--profile="));
                if(profile!=null)Builder.Home=Path.GetFullPath(profile.Substring(10));
                int languageIndex=Array.FindIndex(codes,c=>args.Contains("--"+c));
                using(var f=new Launcher(Math.Max(0,languageIndex))){
                    string dimensions=args.FirstOrDefault(x=>x.StartsWith("--screen="));
                    if(dimensions!=null){
                        var fields=dimensions.Substring(9).Split('x');
                        f.MinimumSize=Size.Empty;
                        f.ClientSize=WindowSize(new Size(int.Parse(fields[0]),int.Parse(fields[1])),int.Parse(fields[2]));
                    }
                    f.Import(args.Skip(2).Where(arg=>!arg.StartsWith("--")).ToArray());
                    using(var bmp=new Bitmap(f.ClientSize.Width,f.ClientSize.Height)){
                        using(var g=Graphics.FromImage(bmp))f.OnPaint(new PaintEventArgs(g,f.ClientRectangle));
                        foreach(Control b in f.Controls)b.DrawToBitmap(bmp,b.Bounds);
                        bmp.Save(args[1],System.Drawing.Imaging.ImageFormat.Png);
                    }
                }
                return 0;
            }
            using(var gate=new Mutex(true,@"Local\KnightInPantsLauncher",out created)){
                if(!created)return 4;
                if(cli) {
                    Builder.Home=Path.GetFullPath(args[args.Length-1]);
                    var inputs=new string[3];
                    for(int i=1;i<args.Length-1;i++){
                        string path=Path.GetFullPath(args[i]);
                        int id=Builder.Detect(path);
                        if(inputs[id]!=null)throw new InvalidDataException("Duplicate IPA");
                        inputs[id]=path;
                    }
                    if(inputs[2]!=null && inputs[0]==null && (Builder.Installed()&1)==0)
                        throw new InvalidDataException("Japanese artwork requires Gold Knights I USA 1.00.08.");
                    if(inputs[0]!=null||inputs[1]!=null)Builder.Build(inputs,(n,s)=>{});
                    if(inputs[2]!=null)Builder.ApplyJapan(inputs[2],true);
                    return Builder.Ready()?0:2;
                }
                var window=new Launcher(ReadLanguage());
                if(args.Length>0)window.Import(args);
                Application.Run(window);
            }
            return 0;
        }catch(Exception e){
            if(cli){try{Directory.CreateDirectory(Builder.Home);File.WriteAllText(Path.Combine(Builder.Home,"launcher.log"),e.ToString());}catch{}}
            else Report(e);
            return 1;
        }
    }
    static bool created;
}


