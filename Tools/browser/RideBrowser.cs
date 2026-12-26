// Optional Windows companion. No Unreal object bindings or credential collection.
using System;
using System.IO;
using System.Drawing;
using System.Collections.Generic;
using System.Diagnostics;
using System.Windows.Forms;
using System.Threading.Tasks;
using System.Runtime.InteropServices;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

sealed class RideBrowser : Form {
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L,T,R,B; }
    sealed class OwnerWindow:IWin32Window {
        public IntPtr Handle {get;private set;}
        public OwnerWindow(IntPtr h){Handle=h;}
    }
    readonly Color ink=Color.FromArgb(17,24,34),accent=Color.FromArgb(78,232,188);
    readonly TabControl tabs=new TabControl();
    readonly TextBox address=new TextBox();
    readonly Label status=new Label();
    readonly ContextMenuStrip marks=new ContextMenuStrip();
    readonly List<string> urls=new List<string>();
    readonly Timer timer=new Timer();
    readonly string folder, bookmarks;
    readonly bool test;
    readonly IntPtr game;
    readonly uint pid;
    CoreWebView2Environment engine;
    WebView2 Current { get {return tabs.SelectedTab==null?null:tabs.SelectedTab.Tag as WebView2;} }
    static bool WebAddress(string value, out Uri uri) {
        uri=null;
        if (String.IsNullOrWhiteSpace(value) || value.Length>4096) return false;
        value=value.Trim();
        if (!value.Contains("://")) value="https://"+value;
        return Uri.TryCreate(value,UriKind.Absolute,out uri) && uri.Scheme==Uri.UriSchemeHttps &&
            uri.UserInfo.Length==0 && !String.IsNullOrEmpty(uri.Host);
    }
    void Report(string msg) {status.Text="  "+msg;}
    void ControlsFor(FlowLayoutPanel row,string label,Action handler,int width) {
        var b=new Button {Text=label,Width=width,Height=32,FlatStyle=FlatStyle.Flat,BackColor=ink,ForeColor=accent,Margin=new Padding(1)};
        b.FlatAppearance.BorderSize=0;
        b.Click+=(s,e)=>handler();
        row.Controls.Add(b);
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
        Text="Manchester Ride   /   Web";
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MaximizeBox=false;MinimizeBox=false;
        BackColor=ink;Font=new Font("Segoe UI",10);
        Padding=new Padding(7);StartPosition=FormStartPosition.Manual;
        ClientSize=new Size(462,700); KeyPreview=true;
        var top=new FlowLayoutPanel {Dock=DockStyle.Top,Height=35,WrapContents=false};
        ControlsFor(top,"Back",()=>{if(Current!=null && Current.CanGoBack)Current.GoBack();},57);
        ControlsFor(top,"Next",()=>{if(Current!=null && Current.CanGoForward)Current.GoForward();},54);
        ControlsFor(top,"Reload",()=>{if(Current!=null && Current.CoreWebView2!=null)Current.Reload();},65);
        ControlsFor(top,"+ Tab",async ()=>{await AddPage();},60);
        ControlsFor(top,"Close tab",ClosePage,85);
        ControlsFor(top,"Return",Close,80);
        var row=new FlowLayoutPanel{Dock=DockStyle.Top,Height=40,WrapContents=false};
        address.Width=276; address.MaxLength=4096; address.Margin=new Padding(3,6,3,0);
        address.KeyDown+=(s,e)=>{if(e.KeyCode==Keys.Enter){e.SuppressKeyPress=true;Go(address.Text);}};
        row.Controls.Add(address);
        ControlsFor(row,"Go",()=>Go(address.Text),41);
        ControlsFor(row,"Save",Bookmark,53);
        ControlsFor(row,"Sites",ShowMarks,55);
        status.Dock=DockStyle.Bottom;status.Height=26;status.ForeColor=Color.White;
        status.TextAlign=ContentAlignment.MiddleLeft;
        tabs.Dock=DockStyle.Fill;tabs.SelectedIndexChanged+=(s,e)=>UpdateAddress();
        Controls.Add(tabs);Controls.Add(status);Controls.Add(row);Controls.Add(top);
        if(test){ShowInTaskbar=false;Opacity=0;Location=new Point(-2000,-2000);}
        else { timer.Interval=200;timer.Tick+=(s,e)=>Follow();timer.Start(); }
        Shown+=async(s,e)=>await StartBrowser();
        FormClosed+=(s,e)=>{timer.Stop();timer.Dispose();marks.Dispose();};
    }
    void Follow() {
        uint p; RECT r;
        if(GetWindowThreadProcessId(game,out p)==0 || p!=pid || !GetWindowRect(game,out r)){Close();return;}
        if(r.L < -20000)return;
        var area=Screen.FromHandle(game).WorkingArea;
        int height=Math.Min(860,Math.Max(340,Math.Min(area.Height-30,r.B-r.T-45)));
        int width=Math.Min(500,area.Width);
        Bounds=new Rectangle(Math.Max(area.Left,Math.Min(area.Right-width,(r.L+r.R-width)/2)),
            Math.Max(area.Top,Math.Min(area.Bottom-height,(r.T+r.B-height)/2)),width,height);
    }
    void Go(string text) {
        Uri u;
        if(!WebAddress(text,out u)){Report("Enter an HTTPS web address.");return;}
        if(Current==null || Current.CoreWebView2==null)return;
        Current.Source=u;Current.Focus();
    }
    void UpdateAddress(){
        var view=Current;
        address.Text=view==null || view.Source==null || view.Source.Scheme!="https"?"":view.Source.AbsoluteUri;
        address.SelectionStart=0;
    }
    void Bookmark(){
        if(Current==null || Current.Source==null || Current.Source.Scheme!="https"){Report("Open a site first.");return;}
        SaveSite(Current.Source);
    }
    void SaveSite(Uri u) {
        // Store just the origin. Never persist login links, query strings or fragments in bookmarks.
        string site=u.GetLeftPart(UriPartial.Authority);
        if(urls.Contains(site))urls.Remove(site);
        else if(urls.Count<40)urls.Add(site);
        else {Report("40 sites saved. Use Save again on one to remove it.");return;}
        try {File.WriteAllLines(bookmarks,urls.ToArray());Report(urls.Contains(site)?"Site saved":"Site removed");}
        catch(IOException){Report("Unable to save site list");}
    }
    void ShowMarks(){
        marks.Items.Clear();
        foreach(string entry in urls){string site=entry;marks.Items.Add(site,null,(s,e)=>Go(site));}
        if(urls.Count==0){Report("Use Save to bookmark a website.");return;}
        marks.Show(Cursor.Position);
    }
    void ClosePage(){
        if(tabs.TabCount<=1){Close();return;}
        var page=tabs.SelectedTab;
        tabs.TabPages.Remove(page);page.Dispose();
    }
    async Task AddPage() {
        if(engine==null || IsDisposed || tabs.TabCount>=4){Report("Up to four tabs.");return;}
        var tab=new TabPage("New tab");
        var view=new WebView2{Dock=DockStyle.Fill};
        tab.Tag=view;tab.Controls.Add(view);tabs.TabPages.Add(tab);tabs.SelectedTab=tab;
        try {
            await view.EnsureCoreWebView2Async(engine);
            if(view.IsDisposed)return;
            var core=view.CoreWebView2;
            core.Settings.IsPasswordAutosaveEnabled=false;
            core.Settings.IsGeneralAutofillEnabled=false;
            core.Settings.IsWebMessageEnabled=false;
            core.Settings.AreHostObjectsAllowed=false;
            core.Settings.AreDevToolsEnabled=false;
            core.NavigationStarting+=(s,e)=>{
                Uri dest;
                if(e.Uri!="about:blank" && !WebAddress(e.Uri,out dest)){e.Cancel=true;Report("Only HTTPS pages can open here.");}
            };
            core.NewWindowRequested+=(s,e)=>{e.Handled=true;Report("Pop-up blocked. Use the system browser for sign-in.");};
            core.DownloadStarting+=(s,e)=>{e.Cancel=true;Report("Downloads are disabled on the phone.");};
            core.PermissionRequested+=(s,e)=>{e.State=CoreWebView2PermissionState.Deny;};
            core.SourceChanged+=(s,e)=>{if(Current==view)UpdateAddress();};
            core.DocumentTitleChanged+=(s,e)=>{
                if(tab.IsDisposed)return;
                string title=core.DocumentTitle;
                tab.Text=String.IsNullOrEmpty(title)?"New tab":title.Substring(0,Math.Min(title.Length,10));
            };
            core.NavigationCompleted+=(s,e)=>{if(Current==view)Report(e.IsSuccess?"HTTPS only    /    Ctrl+L for address":"Page unavailable    /    "+e.WebErrorStatus);};
            address.Focus();Report("Enter a website above. Use your browser for accounts.");
        } catch(Exception ex){if(test)throw;if(!IsDisposed)Report("Could not open tab: "+ex.GetType().Name);}
    }
    protected override bool ProcessCmdKey(ref Message msg,Keys keys){
        if(keys==(Keys.Control|Keys.L)){address.Focus();address.SelectAll();return true;}
        if(keys==(Keys.Control|Keys.W)){ClosePage();return true;}
        return base.ProcessCmdKey(ref msg,keys);
    }
    async Task StartBrowser(){
        try {
            if(!test)Follow();
            engine=await CoreWebView2Environment.CreateAsync(null,Path.Combine(folder,"Profile"),null);
            await AddPage();
            if(!test)return;
            Uri u;
            if(Current==null || Current.CoreWebView2==null || !WebAddress("example.org",out u) ||
                WebAddress("http://example.org",out u) || WebAddress("file:///c:/local",out u) ||
                WebAddress("https://name@example.org",out u))throw new Exception("Navigation checks");
            var ready=new TaskCompletionSource<bool>();
            var view=Current;
            view.CoreWebView2.NavigationCompleted+=(s,e)=>ready.TrySetResult(e.IsSuccess);
            string pageFolder=Path.Combine(Environment.CurrentDirectory,"fixture");
            Directory.CreateDirectory(pageFolder);
            File.WriteAllText(Path.Combine(pageFolder,"index.html"),"<html><head><title>MRQA</title></head><body>Offline browser test</body></html>");
            view.CoreWebView2.SetVirtualHostNameToFolderMapping("mcr.test",pageFolder,CoreWebView2HostResourceAccessKind.Deny);
            Go("https://mcr.test/index.html");
            if(await Task.WhenAny(ready.Task,Task.Delay(8000))!=ready.Task || !ready.Task.Result ||
                view.CoreWebView2.DocumentTitle!="MRQA")throw new Exception("Offline document "+view.CoreWebView2.DocumentTitle+" "+status.Text);
            await AddPage();
            if(tabs.TabCount!=2 || Current==view || Current.CoreWebView2==null)throw new Exception("New tab");
            ClosePage();
            if(Current!=view || tabs.TabCount!=1)throw new Exception("Close tab");
            Uri testSite=new Uri("https://example.org/test?q=sample#b");
            SaveSite(testSite);
            if(File.ReadAllText(bookmarks).Trim()!="https://example.org")throw new Exception("Origin bookmark");
            SaveSite(testSite);
            if(File.ReadAllText(bookmarks).Trim()!="")throw new Exception("Remove bookmark");
            File.WriteAllText("test.txt","PASS WebView2 "+engine.BrowserVersionString+" offline page, HTTPS policy, tab creation and disposal, site save and removal.");
            Environment.ExitCode=0;Close();
        } catch(Exception ex){
            Environment.ExitCode=1;
            if(test)File.WriteAllText("test.txt",ex.ToString());
            else MessageBox.Show("WebView2 could not start. Use the system browser from the phone.","Manchester Ride");
            Close();
        }
    }
    [STAThread] static void Main(string[] args) {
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
