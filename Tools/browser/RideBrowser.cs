// The phone's web browser: a borderless window that sits exactly on the phone's screen and moves with it.
// Runs outside the game so web pages stay in WebView2's own sandbox. No game data, no Unreal bindings, HTTPS only.
// The game shows and hides it with registered window messages, so tabs survive putting the phone away.
using System;
using System.IO;
using System.Net;
using System.Text;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Collections.Generic;
using System.Windows.Forms;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

/// A flat button drawn with lines, so it stays sharp at any size.
sealed class Tap : Control {
    public Action<Graphics,RectangleF,Pen> Draw; public bool On=true; bool over;
    public Tap(){SetStyle(ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer|ControlStyles.UserPaint|ControlStyles.ResizeRedraw,true);SetStyle(ControlStyles.Selectable,false);Cursor=Cursors.Hand;}
    protected override void OnMouseEnter(EventArgs e){over=true;Invalidate();base.OnMouseEnter(e);}
    protected override void OnMouseLeave(EventArgs e){over=false;Invalidate();base.OnMouseLeave(e);}
    protected override void OnPaint(PaintEventArgs e){
        var g=e.Graphics; g.SmoothingMode=SmoothingMode.AntiAlias;
        float s=Math.Min(Width,Height)*.42f;
        if(over && On) using(var b=new SolidBrush(Color.FromArgb(38,255,255,255))) g.FillEllipse(b,(Width-s*2)/2,(Height-s*2)/2,s*2,s*2);
        using(var pen=new Pen(On?RideBrowser.Paper:Color.FromArgb(90,95,100),Math.Max(1.4f,s*.11f)){StartCap=LineCap.Round,EndCap=LineCap.Round,LineJoin=LineJoin.Round})
            if(Draw!=null) Draw(g,new RectangleF((Width-s)/2,(Height-s)/2,s,s),pen);
    }
}

sealed class RideBrowser : Form {
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref Point p);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int RegisterWindowMessage(string name);
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L,T,R,B; }
    sealed class OwnerWindow:IWin32Window {
        public IntPtr Handle {get;private set;}
        public OwnerWindow(IntPtr h){Handle=h;}
    }
    sealed class Page { public WebView2 View; public string Title="New tab"; public bool Start=true, Ours, Loaded; }

    // The phone's logical size and status bar: keep in step with Core/MRPhoneLayout.h.
    const float PhoneW=478,PhoneH=852,ScreenTop=46,Corner=46;
    public const int MaxTabs=8;
    public static readonly Color Dark=Color.FromArgb(11,12,14),Raised=Color.FromArgb(30,33,37),Paper=Color.FromArgb(250,251,247),Lime=Color.FromArgb(224,255,51);
    static readonly int ShowMessage=RegisterWindowMessage("ManchesterRide.Browser.Show"),HideMessage=RegisterWindowMessage("ManchesterRide.Browser.Hide");

    readonly Panel host=new Panel(),top=new Panel(),bottom=new Panel(),pill=new Panel(),sheet=new Panel();
    readonly TextBox address=new TextBox();
    readonly Label note=new Label();
    readonly Tap back=new Tap(),next=new Tap(),home=new Tap(),count=new Tap(),menu=new Tap(),reload=new Tap(),bar=new Tap();
    readonly List<Page> pages=new List<Page>();
    readonly List<string> urls=new List<string>();
    readonly Timer timer=new Timer();
    readonly string folder,bookmarks;
    readonly bool test;
    readonly IntPtr game;
    readonly uint pid;
    CoreWebView2Environment engine;
    Page current;
    float scale=1;
    bool loading,desktop;
    DateTime noteUntil;

    WebView2 Current { get {return current==null?null:current.View;} }
    static bool WebAddress(string value, out Uri uri) {
        uri=null;
        if (String.IsNullOrWhiteSpace(value) || value.Length>4096) return false;
        value=value.Trim();
        if (!value.Contains("://")) value="https://"+value;
        return Uri.TryCreate(value,UriKind.Absolute,out uri) && uri.Scheme==Uri.UriSchemeHttps &&
            uri.UserInfo.Length==0 && !String.IsNullOrEmpty(uri.Host);
    }
    /// What the address bar does with its text: an address if it looks like one, otherwise a search.
    static bool Destination(string text,out Uri uri) {
        uri=null; text=(text??"").Trim();
        if(text.Length==0 || text.Length>2000)return false;
        bool address=!text.Contains(" ") && (text.Contains("://") || text.IndexOf('.')>0 && !text.EndsWith("."));
        if(address)return WebAddress(text,out uri);
        return Uri.TryCreate("https://www.google.com/search?q="+Uri.EscapeDataString(text),UriKind.Absolute,out uri);
    }
    /// Where the browser goes for a game window with this client area: the phone's screen below its status bar.
    static RectangleF DockTo(float width,float height,out float s) {
        s=Math.Max(.01f,Math.Min(height/1080f,width/1100f));
        return new RectangleF((width-PhoneW*s)/2,(height-PhoneH*s)/2+ScreenTop*s,PhoneW*s,(PhoneH-ScreenTop)*s);
    }
    void Report(string msg) {
        note.Text=msg; noteUntil=DateTime.UtcNow.AddSeconds(3.5); note.Visible=true; note.BringToFront();
    }
    RideBrowser(IntPtr owner,uint process,bool testing) {
        test=testing;game=owner;pid=process;
        folder=Path.Combine(test?Environment.CurrentDirectory:Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"ManchesterRide","Browser");
        Directory.CreateDirectory(folder);
        bookmarks=Path.Combine(folder,"sites.txt");
        if(File.Exists(bookmarks)) foreach(string line in File.ReadLines(bookmarks)){
            Uri u;
            if(urls.Count<40 && WebAddress(line,out u))urls.Add(u.GetLeftPart(UriPartial.Authority));
        }
        Text="Manchester Ride Web";
        FormBorderStyle=FormBorderStyle.None; ShowInTaskbar=false; AutoScaleMode=AutoScaleMode.None;
        BackColor=Dark; StartPosition=FormStartPosition.Manual; KeyPreview=true; DoubleBuffered=true;
        top.BackColor=bottom.BackColor=host.BackColor=Dark; pill.BackColor=Dark; sheet.BackColor=Dark; sheet.Visible=false; sheet.AutoScroll=true;
        address.BorderStyle=BorderStyle.None; address.BackColor=Raised; address.ForeColor=Paper; address.MaxLength=2000;
        address.KeyDown+=(s,e)=>{
            if(e.KeyCode==Keys.Enter){e.SuppressKeyPress=true;Go(address.Text);}
        };
        address.Enter+=(s,e)=>{ if(IsHandleCreated)BeginInvoke(new Action(address.SelectAll)); };
        pill.Paint+=(s,e)=>{
            e.Graphics.SmoothingMode=SmoothingMode.AntiAlias;
            using(var path=Round(new RectangleF(0,0,pill.Width-1,pill.Height-1),pill.Height/2f,true)) using(var b=new SolidBrush(Raised))e.Graphics.FillPath(b,path);
        };
        pill.Click+=(s,e)=>address.Focus();
        note.BackColor=Lime; note.ForeColor=Dark; note.TextAlign=ContentAlignment.MiddleCenter; note.Visible=false;

        back.Draw=(g,r,p)=>{g.DrawLines(p,new[]{new PointF(r.Left+r.Width*.65f,r.Top),new PointF(r.Left+r.Width*.2f,r.Top+r.Height*.5f),new PointF(r.Left+r.Width*.65f,r.Bottom)});};
        next.Draw=(g,r,p)=>{g.DrawLines(p,new[]{new PointF(r.Left+r.Width*.35f,r.Top),new PointF(r.Left+r.Width*.8f,r.Top+r.Height*.5f),new PointF(r.Left+r.Width*.35f,r.Bottom)});};
        home.Draw=(g,r,p)=>{g.DrawLines(p,new[]{new PointF(r.Left,r.Top+r.Height*.5f),new PointF(r.Left+r.Width*.5f,r.Top),new PointF(r.Right,r.Top+r.Height*.5f)});
            g.DrawLines(p,new[]{new PointF(r.Left+r.Width*.15f,r.Top+r.Height*.4f),new PointF(r.Left+r.Width*.15f,r.Bottom),new PointF(r.Right-r.Width*.15f,r.Bottom),new PointF(r.Right-r.Width*.15f,r.Top+r.Height*.4f)});};
        count.Draw=(g,r,p)=>{
            using(var path=Round(r,r.Width*.22f,true))g.DrawPath(p,path);
            using(var f=new Font("Segoe UI",r.Height*.55f,FontStyle.Bold,GraphicsUnit.Pixel)) using(var b=new SolidBrush(Paper)) using(var fmt=new StringFormat{Alignment=StringAlignment.Center,LineAlignment=StringAlignment.Center})
                g.DrawString(pages.Count.ToString(),f,b,r,fmt);
        };
        menu.Draw=(g,r,p)=>{using(var b=new SolidBrush(p.Color))for(int i=0;i<3;i++){float d=r.Width*.18f;g.FillEllipse(b,r.Left+r.Width*.5f-d/2,r.Top+i*(r.Height-d)/2,d,d);}};
        reload.Draw=(g,r,p)=>{
            if(loading){g.DrawLine(p,r.Left,r.Top,r.Right,r.Bottom);g.DrawLine(p,r.Right,r.Top,r.Left,r.Bottom);return;}
            g.DrawArc(p,r,-30,-290);
            g.DrawLines(p,new[]{new PointF(r.Right-r.Width*.36f,r.Top+r.Height*.27f),new PointF(r.Right-r.Width*.03f,r.Top+r.Height*.27f),new PointF(r.Right-r.Width*.03f,r.Top-r.Height*.06f)});
        };
        bar.Draw=(g,r,p)=>{
            using(var path=Round(new RectangleF(bar.Width/2f-67*scale,bar.Height/2f-2.5f*scale,134*scale,5*scale),2.5f*scale,true)) using(var b=new SolidBrush(Paper))g.FillPath(b,path);
        };
        back.Click+=(s,e)=>{if(Current!=null && Current.CanGoBack)Current.GoBack();};
        next.Click+=(s,e)=>{if(Current!=null && Current.CanGoForward)Current.GoForward();};
        home.Click+=(s,e)=>StartPage(current);
        count.Click+=(s,e)=>ShowTabs();
        menu.Click+=(s,e)=>ShowMenu();
        reload.Click+=(s,e)=>{if(Current==null || Current.CoreWebView2==null)return;if(loading)Current.CoreWebView2.Stop();else if(current.Start)StartPage(current);else Current.Reload();};
        bar.Click+=(s,e)=>PutAway();

        pill.Controls.Add(address);pill.Controls.Add(reload);
        top.Controls.Add(pill);
        foreach(var b in new Control[]{back,next,home,count,menu,bar})bottom.Controls.Add(b);
        Controls.Add(note);Controls.Add(sheet);Controls.Add(host);Controls.Add(top);Controls.Add(bottom);
        reload.BackColor=Raised;
        if(test){Opacity=0;Bounds=new Rectangle(-3000,-3000,478,806);Arrange();}
        timer.Interval=33;timer.Tick+=(s,e)=>{
            if(note.Visible && DateTime.UtcNow>noteUntil)note.Visible=false;
            if(!test)Follow();
        };
        timer.Start();
        Shown+=async(s,e)=>await StartBrowser();
        FormClosed+=(s,e)=>{timer.Stop();timer.Dispose();};
    }
    static GraphicsPath Round(RectangleF r,float radius,bool all){
        var p=new GraphicsPath(); float d=Math.Max(1,Math.Min(radius*2,Math.Min(r.Width,r.Height)));
        if(all){p.AddArc(r.Left,r.Top,d,d,180,90);p.AddArc(r.Right-d,r.Top,d,d,270,90);} else {p.AddLine(r.Left,r.Top,r.Right,r.Top);}
        p.AddArc(r.Right-d,r.Bottom-d,d,d,0,90);p.AddArc(r.Left,r.Bottom-d,d,d,90,90);p.CloseFigure();return p;
    }
    Font Face(float px,bool bold){return new Font(bold?"Segoe UI Semibold":"Segoe UI",Math.Max(7,px*scale),FontStyle.Regular,GraphicsUnit.Pixel);}
    int Px(float v){return (int)Math.Round(v*scale);}
    void Arrange(){
        scale=ClientSize.Width/PhoneW;
        int w=ClientSize.Width,h=ClientSize.Height;
        top.SetBounds(0,0,w,Px(60)); bottom.SetBounds(0,h-Px(82),w,Px(82)); host.SetBounds(0,Px(60),w,h-Px(142)); sheet.Bounds=host.Bounds;
        pill.SetBounds(Px(16),Px(8),w-Px(32),Px(44));
        address.Font=Face(18,false);
        address.SetBounds(Px(20),(pill.Height-address.Height)/2,pill.Width-Px(72),address.Height);
        reload.SetBounds(pill.Width-Px(50),Px(2),Px(42),Px(40));
        var row=new[]{back,next,home,count,menu}; int step=w/5;
        for(int i=0;i<row.Length;i++)row[i].SetBounds(i*step,Px(2),step,Px(50));
        bar.SetBounds(Px(140),Px(54),w-Px(280),Px(26));
        note.Font=Face(16,true); note.SetBounds(Px(24),h-Px(136),w-Px(48),Px(42));
        using(var p=Round(new RectangleF(0,0,w,h),Corner*scale,false)){var old=Region;Region=new Region(p);if(old!=null)old.Dispose();}
        foreach(var p in pages)Zoom(p);
        pill.Invalidate();
    }
    void Zoom(Page p){ if(p.View!=null && p.View.CoreWebView2!=null){double z=Math.Max(.4,Math.Min(2,scale*PhoneW/412.0*96/DeviceDpi)); if(Math.Abs(p.View.ZoomFactor-z)>.01)p.View.ZoomFactor=z;} }
    /// Stay on the phone while the game window moves or changes size. Close with the game.
    void Follow() {
        uint p; RECT r;
        if(GetWindowThreadProcessId(game,out p)==0 || p!=pid || !GetClientRect(game,out r)){Close();return;}
        if(!Visible || IsIconic(game) || r.R<50 || r.B<50)return;
        var origin=new Point(0,0); ClientToScreen(game,ref origin);
        float s; var d=DockTo(r.R,r.B,out s);
        var b=new Rectangle(origin.X+(int)Math.Round(d.X),origin.Y+(int)Math.Round(d.Y),(int)Math.Round(d.Width),(int)Math.Round(d.Height));
        if(b!=Bounds){bool size=b.Size!=Size;Bounds=b;if(size)Arrange();}
    }
    void PutAway(){ CloseSheet(); if(test)return; Quiet(true); Hide(); SetForegroundWindow(game); }
    /// Pages stop making noise once the phone is away.
    void Quiet(bool on){ foreach(var p in pages)if(p.View!=null && p.View.CoreWebView2!=null)p.View.CoreWebView2.IsMuted=on; }
    protected override void WndProc(ref Message m){
        if(!test && m.Msg==ShowMessage && ShowMessage!=0){ if(!Visible)Show(); Quiet(false); Follow(); Activate(); FocusPage(); return; }
        if(!test && m.Msg==HideMessage && HideMessage!=0){ if(Visible)PutAway(); return; }
        base.WndProc(ref m);
    }
    void FocusPage(){ if(current==null)return; if(current.Start)address.Focus();else if(Current!=null)Current.Focus(); }
    void Go(string text) {
        Uri u; CloseSheet();
        if(!Destination(text,out u)){Report("That is not a web address");return;}
        Open(u);
    }
    void Open(Uri u){
        if(Current==null || Current.CoreWebView2==null)return;
        current.Start=false; Current.Source=u; Current.Focus();
    }
    void UpdateAddress(){
        var view=Current;
        if(!address.Focused || current==null || !current.Start){
            address.Text=current==null || current.Start || view==null || view.Source==null || view.Source.Scheme!="https"?"":view.Source.AbsoluteUri;
            address.SelectionStart=0;
        }
        back.On=view!=null && view.CoreWebView2!=null && view.CanGoBack; next.On=view!=null && view.CoreWebView2!=null && view.CanGoForward;
        back.Invalidate();next.Invalidate();reload.Invalidate();count.Invalidate();
    }
    static string Html(string s){return WebUtility.HtmlEncode(s);}
    void StartPage(Page p){
        if(p==null || p.View==null || p.View.CoreWebView2==null)return;
        CloseSheet();
        var tiles=new List<string[]>{ new[]{"Search","https://www.google.com"},new[]{"Videos","https://m.youtube.com"},new[]{"News","https://www.bbc.co.uk/news"},new[]{"Trams","https://tfgm.com"},new[]{"Wiki","https://en.m.wikipedia.org"},new[]{"Weather","https://www.metoffice.gov.uk"} };
        foreach(var u in urls)if(tiles.Count<16)tiles.Add(new[]{new Uri(u).Host.Replace("www.",""),u});
        var html=new StringBuilder("<!doctype html><meta name=viewport content='width=device-width'><title>New tab</title><style>body{margin:0;background:#0b0c0e;color:#fafbf7;font:15px Segoe UI,sans-serif;padding:34px 20px}h1{font-size:30px;margin:0 0 20px}h1 i{color:#e0ff33;font-style:normal}input{width:100%;box-sizing:border-box;border:0;border-radius:26px;background:#1e2125;color:#fafbf7;font-size:17px;padding:15px 22px;outline:0}input:focus{box-shadow:0 0 0 2px #e0ff33}.g{display:grid;grid-template-columns:repeat(4,1fr);gap:20px 8px;margin-top:32px}a{color:#fafbf7;text-decoration:none;text-align:center;font-size:12px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}b{display:block;width:56px;height:56px;line-height:56px;margin:0 auto 8px;border-radius:19px;background:#1e2125;color:#e0ff33;font-size:22px}</style><h1>Ride<i>//</i>Web</h1><form action='https://www.google.com/search'><input name=q placeholder='Search the web' autocomplete=off></form><div class=g>");
        foreach(var t in tiles)html.Append("<a href='"+Html(t[1])+"'><b>"+Html(t[0].Substring(0,1).ToUpperInvariant())+"</b>"+Html(t[0])+"</a>");
        html.Append("</div>");
        p.Start=true; p.Ours=true; p.Title="New tab";
        p.View.CoreWebView2.NavigateToString(html.ToString());
        UpdateAddress();
    }
    void SaveSite(Uri u) {
        // Store just the origin. Never persist login links, query strings or fragments in bookmarks.
        string site=u.GetLeftPart(UriPartial.Authority);
        if(urls.Contains(site))urls.Remove(site);
        else if(urls.Count<40)urls.Add(site);
        else {Report("40 sites saved already");return;}
        try {File.WriteAllLines(bookmarks,urls.ToArray());Report(urls.Contains(site)?"Added to the start page":"Removed from the start page");}
        catch(IOException){Report("Could not save the site list");}
    }
    // ---- Sheets: the tab list and the menu ----
    void CloseSheet(){ if(!sheet.Visible)return; sheet.Visible=false; foreach(var c in new List<Control>(Each(sheet)))c.Dispose(); sheet.Controls.Clear(); }
    static IEnumerable<Control> Each(Control p){foreach(Control c in p.Controls)yield return c;}
    bool OpenSheet(string name){
        bool same=sheet.Visible && (string)sheet.Tag==name; CloseSheet(); if(same)return false;
        sheet.Tag=name; sheet.Visible=true; sheet.BringToFront(); note.BringToFront(); rowAt=Px(12); return true;
    }
    int rowAt;
    void Row(string label,bool lit,Action run,Action close){
        var l=new Label{Text=label,Font=Face(19,true),ForeColor=lit?Dark:Paper,BackColor=lit?Lime:Raised,TextAlign=ContentAlignment.MiddleLeft,Padding=new Padding(Px(16),0,Px(8),0),AutoEllipsis=true,UseMnemonic=false,Cursor=Cursors.Hand};
        int right=close==null?0:Px(58);
        l.SetBounds(Px(16),rowAt,sheet.Width-Px(32)-right,Px(54)); l.Click+=(s,e)=>BeginInvoke(run); sheet.Controls.Add(l);
        if(close!=null){
            var x=new Tap{BackColor=Raised}; x.Draw=(g,r,p)=>{g.DrawLine(p,r.Left,r.Top,r.Right,r.Bottom);g.DrawLine(p,r.Right,r.Top,r.Left,r.Bottom);};
            x.SetBounds(sheet.Width-Px(16)-Px(54),rowAt,Px(54),Px(54)); x.Click+=(s,e)=>BeginInvoke(close); sheet.Controls.Add(x);
        }
        rowAt+=Px(62);
    }
    void ShowTabs(){
        if(!OpenSheet("tabs"))return;
        foreach(var each in pages.ToArray()){var p=each;Row(p.Title,p==current,()=>{CloseSheet();Select(p);},()=>{CloseSheet();ClosePage(p);if(pages.Count>0)ShowTabs();});}
        Row("+   New tab",false,async()=>{CloseSheet();await AddPage(null);},null);
    }
    void ShowMenu(){
        if(!OpenSheet("menu"))return;
        bool site=current!=null && !current.Start && Current.Source!=null && Current.Source.Scheme=="https";
        Row("+   New tab",false,async()=>{CloseSheet();await AddPage(null);},null);
        if(site){var u=Current.Source;Row(urls.Contains(u.GetLeftPart(UriPartial.Authority))?"Remove from start page":"Add to start page",false,()=>{CloseSheet();SaveSite(u);},null);}
        Row(desktop?"Show phone sites":"Show desktop sites",false,()=>{desktop=!desktop;CloseSheet();foreach(var p in pages)Agent(p);if(!current.Start)Current.Reload();},null);
        if(site){var u=Current.Source;Row("Open in Windows browser",false,()=>{CloseSheet();System.Diagnostics.Process.Start(u.AbsoluteUri);},null);}
        Row("Clear browsing data",false,async()=>{CloseSheet();await Current.CoreWebView2.Profile.ClearBrowsingDataAsync();Report("Browsing data cleared");},null);
        Row("Close browser",false,()=>{if(!test)SetForegroundWindow(game);Close();},null);
    }
    void Agent(Page p){
        string full=engine.BrowserVersionString,major=full.Split('.')[0];
        p.View.CoreWebView2.Settings.UserAgent=desktop?"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/"+major+".0.0.0 Safari/537.36":
            "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/"+major+".0.0.0 Mobile Safari/537.36";
    }
    void Select(Page p){
        current=p; foreach(var o in pages)o.View.Visible=o==p; loading=false; UpdateAddress(); FocusPage();
    }
    void ClosePage(Page p){
        int at=pages.IndexOf(p); if(at<0)return;
        pages.RemoveAt(at); host.Controls.Remove(p.View); p.View.Dispose();
        if(pages.Count==0){Close();return;}
        if(current==p)Select(pages[Math.Min(at,pages.Count-1)]); else UpdateAddress();
    }
    async Task AddPage(Uri first) {
        if(engine==null || IsDisposed)return;
        if(pages.Count>=MaxTabs){Report(MaxTabs+" tabs are open. Close one first.");return;}
        var view=new WebView2{Dock=DockStyle.Fill,DefaultBackgroundColor=Dark};
        var tab=new Page{View=view};
        pages.Add(tab);host.Controls.Add(view);
        current=tab;foreach(var o in pages)o.View.Visible=o==tab;
        try {
            await view.EnsureCoreWebView2Async(engine);
            if(view.IsDisposed)return;
            var core=view.CoreWebView2;
            core.Settings.IsPasswordAutosaveEnabled=false;
            core.Settings.IsGeneralAutofillEnabled=false;
            core.Settings.IsWebMessageEnabled=false;
            core.Settings.AreHostObjectsAllowed=false;
            core.Settings.AreDevToolsEnabled=false;
            core.Settings.IsStatusBarEnabled=false;
            Agent(tab);Zoom(tab);
            core.NavigationStarting+=(s,e)=>{
                Uri dest;
                bool ours=tab.Ours && e.Uri.StartsWith("data:",StringComparison.Ordinal); tab.Ours=false;
                if(!ours && e.Uri!="about:blank" && !WebAddress(e.Uri,out dest)){e.Cancel=true;Report("Only secure (https) pages open here");return;}
                tab.Start=ours; if(current==tab){loading=!ours;CloseSheet();UpdateAddress();}
            };
            core.NewWindowRequested+=(s,e)=>{
                // A page may open one new tab when the rider taps a link. Anything it opens by itself is blocked.
                e.Handled=true; Uri u;
                if(!e.IsUserInitiated || !WebAddress(e.Uri,out u)){Report("Pop-up blocked");return;}
                BeginInvoke(new Action(async()=>await AddPage(u)));
            };
            core.DownloadStarting+=(s,e)=>{e.Cancel=true;Report("Downloads are off on the phone");};
            core.PermissionRequested+=(s,e)=>{e.State=CoreWebView2PermissionState.Deny;};
            core.SourceChanged+=(s,e)=>{if(current==tab)UpdateAddress();};
            core.HistoryChanged+=(s,e)=>{if(current==tab)UpdateAddress();};
            core.DocumentTitleChanged+=(s,e)=>{tab.Title=tab.Start || String.IsNullOrEmpty(core.DocumentTitle)?"New tab":core.DocumentTitle;};
            core.NavigationCompleted+=(s,e)=>{
                tab.Loaded=true;
                if(current!=tab)return;
                loading=false;UpdateAddress();
                if(!e.IsSuccess && e.WebErrorStatus!=CoreWebView2WebErrorStatus.OperationCanceled)Report("Page did not load: "+e.WebErrorStatus);
            };
            core.ProcessFailed+=(s,e)=>{if(!IsDisposed)Report("That page stopped. Reload to try again.");};
            core.WindowCloseRequested+=(s,e)=>BeginInvoke(new Action(()=>ClosePage(tab)));
            view.KeyDown+=(s,e)=>{if(Shortcut(e.KeyData))e.Handled=true;};
            if(first!=null)Open(first);else {StartPage(tab);if(!test)address.Focus();}
        } catch(Exception ex){if(test)throw;if(!IsDisposed)Report("Could not open a tab: "+ex.GetType().Name);}
    }
    bool Shortcut(Keys keys){
        if(keys==(Keys.Control|Keys.L)){address.Focus();address.SelectAll();return true;}
        if(keys==(Keys.Control|Keys.W)){ClosePage(current);return true;}
        if(keys==(Keys.Control|Keys.T)){BeginInvoke(new Action(async()=>await AddPage(null)));return true;}
        if(keys==Keys.Escape){if(sheet.Visible)CloseSheet();else PutAway();return true;}
        return false;
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys keys){ return Shortcut(keys) || base.ProcessCmdKey(ref msg,keys); }
    async Task StartBrowser(){
        try {
            if(!test)Follow();
            var options=new CoreWebView2EnvironmentOptions();
            engine=await CoreWebView2Environment.CreateAsync(null,Path.Combine(folder,"Profile"),options);
            await AddPage(null);
            if(!test)return;
            Uri u;
            if(Current==null || Current.CoreWebView2==null || !WebAddress("example.org",out u) ||
                WebAddress("http://example.org",out u) || WebAddress("file:///c:/local",out u) ||
                WebAddress("https://name@example.org",out u))throw new Exception("Navigation checks");
            if(!Destination("tram times today",out u) || u.Host!="www.google.com" || !u.Query.Contains("tram%20times%20today") ||
                !Destination("example.org/a",out u) || u.Host!="example.org" || Destination("http://example.org",out u) ||
                Destination("file:///c:/x.txt",out u) || Destination("  ",out u))throw new Exception("Address bar");
            float k; var full=DockTo(1920,1080,out k);
            if(k!=1 || full.X!=721 || full.Y!=160 || full.Width!=478 || full.Height!=806)throw new Exception("Phone position "+full);
            var small=DockTo(1280,720,out k);
            if(Math.Abs(small.Width-478*2/3f)>.1f || Math.Abs(small.X+small.Width/2-640)>.1f || small.Bottom>720)throw new Exception("Small window "+small);
            for(int i=0;i<200 && !current.Loaded;i++)await Task.Delay(50);
            if(!current.Loaded || !current.Start || Current.CoreWebView2.DocumentTitle!="New tab" || address.Text!="")throw new Exception("Start page");
            var ready=new TaskCompletionSource<bool>();
            var view=Current;
            view.CoreWebView2.NavigationCompleted+=(s,e)=>{if(view.Source!=null && view.Source.Host=="mcr.test")ready.TrySetResult(e.IsSuccess);}; // not the start page finishing late
            string pageFolder=Path.Combine(Environment.CurrentDirectory,"fixture");
            Directory.CreateDirectory(pageFolder);
            File.WriteAllText(Path.Combine(pageFolder,"index.html"),"<html><head><title>MRQA</title></head><body>Offline browser test</body></html>");
            view.CoreWebView2.SetVirtualHostNameToFolderMapping("mcr.test",pageFolder,CoreWebView2HostResourceAccessKind.Deny);
            Go("https://mcr.test/index.html");
            if(await Task.WhenAny(ready.Task,Task.Delay(8000))!=ready.Task || !ready.Task.Result ||
                view.CoreWebView2.DocumentTitle!="MRQA")throw new Exception("Offline document "+view.CoreWebView2.DocumentTitle+" "+note.Text);
            string agent=await view.CoreWebView2.ExecuteScriptAsync("navigator.userAgent");
            if(!agent.Contains("Mobile"))throw new Exception("Phone pages "+agent);
            // A page cannot walk the browser to a local file.
            await view.CoreWebView2.ExecuteScriptAsync("location.href='file:///c:/windows/win.ini'"); await Task.Delay(400);
            if(view.Source.Host!="mcr.test")throw new Exception("Left the secure page");
            await AddPage(null);
            if(pages.Count!=2 || Current==view || Current.CoreWebView2==null)throw new Exception("New tab");
            ShowTabs(); if(!sheet.Visible || sheet.Controls.Count!=5)throw new Exception("Tab list "+sheet.Controls.Count);
            ShowTabs(); if(sheet.Visible)throw new Exception("Tab list closes");
            ClosePage(current);
            if(Current!=view || pages.Count!=1 || address.Text!="https://mcr.test/index.html")throw new Exception("Close tab");
            Uri testSite=new Uri("https://example.org/test?q=sample#b");
            SaveSite(testSite);
            if(File.ReadAllText(bookmarks).Trim()!="https://example.org")throw new Exception("Origin bookmark");
            SaveSite(testSite);
            if(File.ReadAllText(bookmarks).Trim()!="")throw new Exception("Remove bookmark");
            File.WriteAllText("test.txt","PASS WebView2 "+engine.BrowserVersionString+" offline page, HTTPS policy, address bar and search, docking to the phone, start page, phone pages, tab creation, list and disposal, site save and removal.");
            Environment.ExitCode=0;Close();
        } catch(Exception ex){
            Environment.ExitCode=1;
            if(test)File.WriteAllText("test.txt",ex.ToString());
            else MessageBox.Show(this,"The browser could not start. WebView2 may be missing; the phone can still open pages in your Windows browser.","Manchester Ride");
            Close();
        }
    }
    [STAThread] static void Main(string[] args) {
        try{SetProcessDpiAwarenessContext(new IntPtr(-4));}catch(EntryPointNotFoundException){}
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        bool testing=args.Length==1 && args[0]=="--self-test";
        long window=0;uint parent=0;
        if(!testing && (args.Length!=2 || !long.TryParse(args[0],out window) || !uint.TryParse(args[1],out parent)))return;
        var owner=new IntPtr(window);
        uint actual;
        if(!testing && (GetWindowThreadProcessId(owner,out actual)==0 || actual!=parent))return;
        var form=new RideBrowser(owner,parent,testing);
        if(!testing)form.Show(new OwnerWindow(owner));
        Application.Run(form);
    }
}
