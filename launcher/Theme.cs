using System.IO;
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Windows.Forms;
using System.Runtime.InteropServices;

// Position from a 1080 x 816 reference frame. All text is drawn at the final
// device size so Windows does not need to enlarge a bitmap of the launcher.
sealed partial class Launcher {
    static readonly Color Ink=Color.FromArgb(11,14,21), Paper=Color.FromArgb(237,242,250),
        Steel=Color.FromArgb(108,132,165), Muted=Color.FromArgb(175,186,202),
        Pending=Color.FromArgb(137,201,255), Ready=Color.FromArgb(124,225,172),
        Red=Color.FromArgb(255,151,154);
    static readonly Bitmap[] helmets={Crest.Render(260,false),Crest.Render(260,true)};
    const int W=1080, H=816;
    float scale=1;
    int leftEdge,topEdge;
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr awareness);
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    static void EnableDpi(){
        try { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
        catch(EntryPointNotFoundException){SetProcessDPIAware();}
    }
    static Size WindowSize(Size work,float dpi){
        double desired=Math.Max(dpi/96.0,work.Height*.78/H);
        double fit=Math.Min((work.Width-32*dpi/96)/W,(work.Height-68*dpi/96)/H);
        double s=Math.Max(.45,Math.Min(desired,fit));
        return new Size((int)Math.Round(W*s),(int)Math.Round(H*s));
    }
    int Px(float n){return (int)Math.Round(n*scale);}
    Rectangle Box(float x,float y,float w,float h){
        return new Rectangle(leftEdge+Px(x),topEdge+Px(y),Px(w),Px(h));
    }
    protected override void OnResize(EventArgs e){
        base.OnResize(e);
        if(folder==null || ClientSize.Height<1 || ClientSize.Width<1)return;
        LayoutScreen();
    }
    void LayoutScreen(){
        scale=Math.Min(ClientSize.Width/(float)W,ClientSize.Height/(float)H);
        leftEdge=(ClientSize.Width-Px(W))/2;
        topEdge=(ClientSize.Height-Px(H))/2;
        for(int i=0;i<2;++i)
            Place(browse[i],Box(132+i*516,529,300,53),21);
        Place(japan,Box(745,603,277,46),19);
        Place(language,Box(835,727,212,55),20);
        Place(folder,Box(22,727,255,55),20);
        Place(action,Box(320,718,440,64),24);
        Invalidate();
    }
    void Place(Button b,Rectangle bounds,int fontSize){
        b.Bounds=bounds;
        int px=Math.Max(13,Px(fontSize));
        if(b.Font.Unit==GraphicsUnit.Pixel && b.Font.Size==px)return;
        Font old=b.Font;
        b.Font=new Font("Segoe UI",px,b==folder||b==language ? FontStyle.Regular : FontStyle.Bold,GraphicsUnit.Pixel);
        if(old.Unit==GraphicsUnit.Pixel)old.Dispose();
    }
    enum Style { Select, Main, Plain }
    sealed class LaunchButton : Button {
        readonly Style kind;
        bool hover,held;
        public LaunchButton(Style look,Action click){
            kind=look;
            FlatStyle=FlatStyle.Flat;
            FlatAppearance.BorderSize=0;
            UseVisualStyleBackColor=false;
            BackColor=Ink;
            Cursor=Cursors.Hand;
            Click+=(sender,e)=>click();
            DoubleBuffered=true;
        }
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e); hover=true;Invalidate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);hover=held=false;Invalidate();}
        protected override void OnMouseDown(MouseEventArgs e){base.OnMouseDown(e);held=true;Invalidate();}
        protected override void OnMouseUp(MouseEventArgs e){base.OnMouseUp(e);held=false;Invalidate();}
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;
            bool hot=Enabled&&(hover||Focused&&ShowFocusCues);
            bool primary=kind==Style.Main, plain=kind==Style.Plain;
            int edge=Math.Max(1,Height/32);
            var border=!Enabled?Color.FromArgb(59,68,85):hot?Paper:Steel;
            Color fill=!Enabled?Color.FromArgb(32,38,49):held?Color.FromArgb(23,44,77):
                primary?(hot?Color.FromArgb(48,104,181):Color.FromArgb(37,80,148)):
                hot?Color.FromArgb(49,67,92):Color.FromArgb(29,38,54);
            g.Clear(Ink);
            if(!plain||hot){
                int w=Width-1,h=Height-1,c=Math.Max(5,Height/7);
                var shape=new[]{new Point(c,edge),new Point(w-c,edge),new Point(w-edge,c),new Point(w-edge,h-c),
                    new Point(w-c,h-edge),new Point(c,h-edge),new Point(edge,h-c),new Point(edge,c)};
                using(var brush=new LinearGradientBrush(ClientRectangle,ControlPaint.Light(fill,.09f),ControlPaint.Dark(fill,.25f),90f))
                    g.FillPolygon(brush,shape);
                using(var pen=new Pen(border,edge*2))g.DrawPolygon(pen,shape);

            }
            Color color=Enabled?(hot?Color.White:Paper):Color.FromArgb(148,158,174);
            var area=ClientRectangle;
            if(held)area.Offset(0,edge);
            var flags=TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|
                TextFormatFlags.NoPadding|TextFormatFlags.SingleLine|TextFormatFlags.NoPrefix;
            var measured=TextRenderer.MeasureText(g,Text,Font,Size.Empty,flags);
            float ratio=Math.Min(1f,Math.Min((Width-Height*.75f)/measured.Width,Height*.76f/measured.Height));
            using(var face=new Font(Font.FontFamily,Font.Size*ratio,Font.Style,GraphicsUnit.Pixel))
                TextRenderer.DrawText(g,Text,face,area,color,flags);
            if(Focused&&ShowFocusCues)ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(area,-8,-6),Paper,fill);
        }
    }
    Button Add(Style kind,Action click){
        var b=new LaunchButton(kind,click);
        Controls.Add(b);
        return b;
    }
    void Caption(Graphics g,string value,Rectangle bounds,int size,Color color,bool bold=false,bool wrap=false){
        using(var font=new Font("Segoe UI",Math.Max(13,Px(size)),bold?FontStyle.Bold:FontStyle.Regular,GraphicsUnit.Pixel)){
            var flags=TextFormatFlags.NoPrefix|TextFormatFlags.NoPadding|TextFormatFlags.HorizontalCenter|
                TextFormatFlags.VerticalCenter|(wrap?TextFormatFlags.WordBreak:TextFormatFlags.SingleLine|TextFormatFlags.EndEllipsis);
            var measured=TextRenderer.MeasureText(g,value,font,new Size(bounds.Width,4096),flags & ~(TextFormatFlags.VerticalCenter|TextFormatFlags.HorizontalCenter|TextFormatFlags.EndEllipsis));
            if(wrap&&measured.Height>bounds.Height){
                using(var smaller=new Font(font.FontFamily,Math.Max(Px(16),font.Size*bounds.Height/measured.Height),font.Style,GraphicsUnit.Pixel))
                    TextRenderer.DrawText(g,value,smaller,bounds,color,flags);
            }else TextRenderer.DrawText(g,value,font,bounds,color,flags);
        }
    }
    void PaintTitle(Graphics g){
        if(covers[0]==null){
            Inscription(g,"K N I G H T   I N   P A N T S",44,42,Paper);
            return;
        }
        Bitmap letters=covers[0].Detail;
        // 12-pixel glyphs from the original HUD. Black is the transparent key.
        const string keys="0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ!";
        var previous=g.InterpolationMode;
        g.InterpolationMode=InterpolationMode.NearestNeighbor;
        using(var attr=new ImageAttributes()){
            attr.SetColorKey(Color.Black,Color.Black);
            // Reuse the HUD glyphs with cool silver highlights.
            attr.SetColorMatrix(new ColorMatrix(new float[][]{
                new float[]{.63f,.73f,.86f,0,0},new float[]{.54f,.53f,.45f,0,0},
                new float[]{0,0,0,0,0},new float[]{0,0,0,1,0},new float[]{0,0,0,0,1}}));
            int x=220;
            foreach(char c in "KNIGHT IN PANTS"){
                if(c==' '){x+=29;continue;}
                int i=keys.IndexOf(c);
                g.DrawImage(letters,Box(x-(c=='I'?11:0),24,43,43),i%21*12,i/21*12,12,12,GraphicsUnit.Pixel,attr);
                x+=c=='I'?27:48;
            }
        }
        g.InterpolationMode=previous;
    }
    void Art(Graphics g,Bitmap image,int x,int y,int height,bool dim){
        float width=height*image.Width/(float)image.Height;
        var bounds=Box(x-width/2,y,width,height);
        if(!dim){g.DrawImage(image,bounds);return;}
        using(var attr=new ImageAttributes()){
            attr.SetColorMatrix(new ColorMatrix(new float[][]{
                new float[]{.26f,.28f,.3f,0,0},new float[]{.51f,.55f,.6f,0,0},
                new float[]{.09f,.1f,.11f,0,0},new float[]{0,0,0,.68f,0},new float[]{0,0,0,0,1}}));
            g.DrawImage(image,bounds,0,0,image.Width,image.Height,GraphicsUnit.Pixel,attr);
        }
    }
    void PaintStatus(Graphics g,int index,int center,Slot status){
        bool installed=status==Slot.Installed, missing=status==Slot.Missing;
        Color accent=installed?Ready:missing?Muted:status==Slot.NeedsFile?Red:Pending;
        string text=SlotLabel(status);
        using(var face=new Font("Segoe UI",Math.Max(13,Px(23)),FontStyle.Bold,GraphicsUnit.Pixel)){
            var flags=TextFormatFlags.NoPadding|TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine;
            int width=TextRenderer.MeasureText(g,text,face,Size.Empty,flags).Width;
            int x=leftEdge+Px(center)-(width+Px(37))/2, y=topEdge+Px(472);
            var prior=g.SmoothingMode;
            g.SmoothingMode=SmoothingMode.AntiAlias;
            using(var pen=new Pen(accent,Math.Max(1.6f,scale*2.35f))){
                pen.StartCap=pen.EndCap=LineCap.Round;
                int cx=x+Px(12);
                g.DrawEllipse(pen,cx-Px(12),y-Px(12),2*Px(12),2*Px(12));
                if(installed)
                    g.DrawLines(pen,new[]{new Point(cx-Px(6),y),new Point(cx-Px(2),y+Px(4)),new Point(cx+Px(6),y-Px(5))});
                else if(missing)
                    g.DrawLine(pen,cx-Px(5),y,cx+Px(5),y);
                else if(status==Slot.NeedsFile){
                    g.DrawLine(pen,cx,y-Px(6),cx,y+Px(1));
                    g.DrawLine(pen,cx,y+Px(5),cx,y+Px(6));
                }else{
                    g.DrawLine(pen,cx,y-Px(6),cx,y);
                    g.DrawLine(pen,cx,y,cx+Px(5),y+Px(3));
                }
            }
            g.SmoothingMode=prior;
            TextRenderer.DrawText(g,text,face,new Rectangle(x+Px(37),y-Px(19),width+3,Px(38)),accent,flags);
        }
        Caption(g,IpaRequirement(index),Box(center-245,489,490,32),19,missing || status==Slot.NeedsFile ? Paper : Muted);
    }
    void Inscription(Graphics g,string value,int y,int size,Color ink,int x=540){
        using(var face=new Font("Georgia",Px(size),FontStyle.Bold,GraphicsUnit.Pixel))
        using(var fill=new SolidBrush(ink))
        using(var format=new StringFormat{Alignment=StringAlignment.Center,LineAlignment=StringAlignment.Center}){
            g.DrawString(value,face,Brushes.Black,leftEdge+Px(x+2),topEdge+Px(y+3),format);
            g.DrawString(value,face,fill,leftEdge+Px(x),topEdge+Px(y),format);
        }
    }
    void EmptySlot(Graphics g,int index,int x){
        var accent=index==0?Color.FromArgb(188,83,106):Color.FromArgb(79,152,196);
        using(var line=new Pen(accent,Math.Max(1,Px(2)))){
            foreach(int sign in new[]{-1,1})
                g.DrawLine(line,leftEdge+Px(x+sign*35),topEdge+Px(344),leftEdge+Px(x+sign*114),topEdge+Px(344));
        }
        var previous=g.InterpolationMode;
        g.InterpolationMode=InterpolationMode.NearestNeighbor;
        g.DrawImage(helmets[index],Box(x-78,156,156,156));
        g.InterpolationMode=previous;
        Inscription(g,index==0?"I":"II",344,35,Paper,x);
        Inscription(g,"GOLD KNIGHTS",396,32,Paper,x);
    }
    void Scene(Graphics g){
        g.Clear(Ink);
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.PixelOffsetMode=PixelOffsetMode.HighQuality;
        if(covers[1]!=null)g.DrawImage(covers[1].Detail,Box(0,103,1080,360));
        else using(var light=new LinearGradientBrush(Box(0,103,W,360),Color.FromArgb(21,31,53),Color.FromArgb(45,69,101),90f))
            g.FillRectangle(light,Box(0,103,W,360));
        using(var shadow=new SolidBrush(Color.FromArgb(88,Ink)))g.FillRectangle(shadow,Box(0,103,1080,360));
        using(var fade=new LinearGradientBrush(Box(0,102,W,119),Ink,Color.FromArgb(0,Ink),90f))
            g.FillRectangle(fade,Box(0,103,W,117));
        using(var fade=new LinearGradientBrush(Box(0,390,W,75),Color.FromArgb(0,Ink),Ink,90f))
            g.FillRectangle(fade,Box(0,391,W,73));
        PaintTitle(g);
        Caption(g,"by yeiben99",Box(370,783,340,30),17,Muted);
        for(int i=0;i<2;i++){
            int center=282+516*i;
            Slot status=SlotState(i);
            bool dim=status==Slot.Missing || status==Slot.NeedsFile;
            Cover cover=covers[i];
            if(cover==null)EmptySlot(g,i,center);
            else{
                Art(g,cover.Title,center,134,111,dim);
                Art(g,cover.Partner,center+81,255,186,dim);
                Art(g,cover.Hero,center-74,250,196,dim);
            }
            PaintStatus(g,i,center,status);
        }
        using(var border=new SolidBrush(Color.FromArgb(60,74,95)))
            g.FillRectangle(border,Box(39,594,1002,2));
        if(busy)using(var progress=new SolidBrush(Pending))
            g.FillRectangle(progress,Box(39,592,1002*percent/100,6));
    }
}

