using System.Drawing;

// A small pixel grid keeps the visor legible at taskbar sizes.
public static class Crest {
    static readonly string[] helm = {
        "          #######         ",
        "        ##ppppppp##       ",
        "       #pHHppprrrpp#      ",
        "      #pHpprrr###rp##     ",
        "      #pprr##    #rp#     ",
        "       #pr#       #rr#    ",
        "       ######      #r#    ",
        "      #whhhss#      ##    ",
        "     ##hsssssd##          ",
        "   ##hhwwwmshhsd##        ",
        "  #shwwhmwmsdshhsd#       ",
        "  #hwwhsmwmsddshsd#       ",
        " #hwhhssmwmsddsshmd#      ",
        " #hwhsssmhmsddssmsh#      ",
        " #wwwwwhhhhhhssmmsh#      ",
        " #hhm###########mhd#      ",
        " #ssm#HHp###prr#mdd#      ",
        " #dhshhhhwwwsssmshd#      ",
        "  #dhm#m#whs#d#dsh#       ",
        "  #dsm#m#whs#d#dsd#       ",
        "   #sm#m#whs#d#dd#        ",
        "   #dshhshhssmmmd#        ",
        "    ##dsshhssdd##         ",
        "      ##dssd##            ",
        "        ####              "
    };
    public static Bitmap Render(int side, bool second) {
        const string keys="#dmshwprH";
        var palette=new[]{0x080e21,0x263552,0x485c81,0x859ec1,0xc0d8ee,0xf5fbff,
            second?0x40baf2:0xe54764,second?0x1e6098:0x902544,second?0xacf6ff:0xff9a94};
        var result=new Bitmap(side,side);
        for(int y=0;y<side;y++) {
            string row=helm[(2*y+1)*helm.Length/(2*side)];
            for(int x=0;x<side;x++) {
                int col=(2*x+1)*26/(2*side)-1;
                if(col<0||col>=row.Length)continue;
                int index=keys.IndexOf(row[col]);
                if(index>=0)result.SetPixel(second?side-1-x:x,y,Color.FromArgb(255,Color.FromArgb(palette[index])));
            }
        }
        return result;
    }
}
