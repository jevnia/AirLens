using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Microsoft.Win32;
using System.Diagnostics;
using System.Text;
using System.Globalization;

[assembly: System.Runtime.Versioning.SupportedOSPlatform("windows")]
namespace AirLens;

public partial class Center:Window
{
    static string[] Sources=>["Media Foundation",UiText.Direct];
    static readonly (int W,int H)[] Dimensions=[(1920,1080),(1280,720),(3840,2160),(1440,1080),
        (1080,1440),(1080,1920),(720,1280),(2160,2880)];
    static readonly string[] Sizes=Dimensions.Select(d=>$"{d.W} × {d.H}").ToArray();
    static string[] WhiteNames=>["",UiText.Auto,UiText.Incandescent,UiText.Fluorescent,UiText.Warm,UiText.Sun,UiText.Cloudy,UiText.Dusk,UiText.Shade];
    static readonly int[] Props=[3,6,4,0];

    readonly DispatcherTimer timer=new(){Interval=TimeSpan.FromSeconds(2.6)};
    readonly ManualResetEvent stop=new(false);
    readonly SemaphoreSlim transition=new(1,1);
    readonly NumericUpDown[] values=new NumericUpDown[4];
    readonly CheckBox[] automatic=new CheckBox[4];
    readonly Button[] apply=new Button[4];
    readonly string[] args;
    readonly bool testing;
    int[] whiteModes=[];
    Stats stats;
    int revision;
    bool quitting,closing,connected,polling,loading,reload,syncing,unbinding,changing;
    bool settingDirection,hasRoll;
    bool? compact;
    string phone="",peer="";
    Task<int>? session;

    static string Binding()=>Registry.GetValue(@"HKEY_LOCAL_MACHINE\SOFTWARE\AirLens\Connection","Binding","") is string {Length:101} b?b[..36]:"";
    bool preferNative,choosingNative;
    int SourceId=>Source.SelectedIndex==1?2:0;
    int Mode=>SizeBox.SelectedIndex>=3 ? SizeBox.SelectedIndex*3+Fps.SelectedIndex : SizeBox.SelectedIndex+Fps.SelectedIndex*3;
    void SelectMode(int index)
    {
        SizeBox.SelectedIndex=index>=9?index/3:index%3;
        Fps.SelectedIndex=index>=9?index%3:index/3;
    }
    public Center():this([]){}
    public Center(string[] args)
    {
        this.args=args;
        testing=args.Length>0&&args[0] is "check" or "smoke" or "layout";
        if(testing&&args[^1] is "en" or "zh-CN")UiLanguage.Mode=args[^1]=="en"?1:2;
        InitializeComponent();
        using(var ico=typeof(Center).Assembly.GetManifestResourceStream("AirLens.ico")!)Icon=new WindowIcon(ico);
        using(var logo=typeof(Center).Assembly.GetManifestResourceStream("Logo.png")!)Logo.Source=new Bitmap(logo);
        SizeBox.ItemsSource=Sizes;Fps.ItemsSource=new[]{"30 fps","24 fps","15 fps"};
        int kind=0,mode=9;
        if(args.Length>=3&&args[0] is "check" or "--preview"){
            int offset=args[0]=="check"?2:1;
            if(args.Length>offset+1&&int.TryParse(args[offset],out int k)&&k is >=0 and <=2
              &&int.TryParse(args[offset+1],out int m)&&m>=0&&m<Dimensions.Length*3){kind=k;mode=m;}
        }
        ApplyLanguage();
        Source.SelectedIndex=kind==2?1:0;SelectMode(mode);
        if(!testing && Screens.Primary is { } screen){
            var width=screen.WorkingArea.Width/screen.Scaling;
            var height=screen.WorkingArea.Height/screen.Scaling;
            MinHeight=Math.Min(MinHeight,Math.Max(420,height-52));
            Width=Math.Clamp(width-56,MinWidth,Width);
            Height=Math.Clamp(height-58,MinHeight,Height);
        }
        BuildEditors();
        LanguagePicker.SelectionChanged+=(_,_)=>{
            if(syncing||LanguagePicker.SelectedIndex<0||LanguagePicker.SelectedIndex==UiLanguage.Mode)return;
            UiLanguage.Choose(LanguagePicker.SelectedIndex);
            ApplyLanguage();RefreshBinding();RenderReport();Poll();
        };
        if(testing){
            ShowActivated=false;ShowInTaskbar=false;WindowStartupLocation=WindowStartupLocation.Manual;
            Position=new PixelPoint(-28000,-28000);Opacity=0;
        }
        PairPanelButton.Click+=(_,_)=>{
            PairPanel.IsVisible=!PairPanel.IsVisible;
            confirmForget="";RefreshBinding();
        };
        Forget.Click+=async (_,_)=>await ForgetAsync();
        Start.Click+=async (_,_)=>await ChangeSession(session==null);
        Lens.Click+=async (_,_)=>await Send(phone.Contains(" front")?"/lens/back":"/lens/front");
        Refresh.Click+=(_,_)=>LoadControls();
        Reset.Click+=(_,_)=>{Engine.ResetStats();stats=default;RenderReport();};
        Export.Click+=async (_,_)=>await ExportAsync();
        Source.SelectionChanged+=(_,_)=>{if(syncing)return;FormatChanged();LoadControls();};
        preferNative=!testing&&args.FirstOrDefault()!="--preview";
        SizeBox.SelectionChanged+=(_,_)=>{if(!choosingNative)preferNative=false;FormatChanged();};
        Fps.SelectionChanged+=(_,_)=>FormatChanged();
        White.SelectionChanged+=async (_,_)=>{
            int i=White.SelectedIndex;if(!syncing&&i>=0&&i<whiteModes.Length)await Send($"/param/wb/{whiteModes[i]}/2");
        };
        Profile.SelectionChanged+=async (_,_)=>{if(!syncing&&Profile.SelectedIndex>=0)await Send("/mode/"+Profile.SelectedIndex);};
        Direction.SelectionChanged+=async (_,_)=>{
            int i=Direction.SelectedIndex;
            if(syncing||settingDirection||i<0||!hasRoll)return;
            int kind=SourceId,flags=i==0?1:2,value=i==4?-90:Math.Max(0,i-1)*90;
            settingDirection=true;EnableControls();
            try{
                bool ok=await Task.Run(()=>Engine.ParameterCall(kind,2,value,flags,out var p)==0&&p.Flags==flags&&(flags==1||p.Value==value));
                Notice.Text=ok?UiText.Rotated:UiText.RotateFailed;
            }finally{settingDirection=false;LoadControls();}
        };
        Stage.SizeChanged+=(_,_)=>Fit();
        SizeChanged+=(_,_)=>Reflow();
        timer.Tick+=(_,_)=>Poll();
        Opened+=OnOpen;
        Closing+=OnClosing;
        Closed+=(_,_)=>{timer.Stop();stop.Dispose();};
        EnableControls();
    }

    readonly TextBlock[] editorLabels=new TextBlock[4];
    static string[] EditorNames=>[UiText.Zoom,UiText.Focus,UiText.Exposure,UiText.Ev];
    void ApplyLanguage()
    {
        syncing=true;
        try{
            TranslateLabels();
            static void Options(ComboBox box,string[] labels){
                int selected=box.SelectedIndex;
                box.ItemsSource=labels;
                box.SelectedIndex=selected;
            }
            LanguagePicker.ItemsSource=new[]{UiLanguage.Chinese?"跟随系统":"System","English","简体中文"};
            LanguagePicker.SelectedIndex=UiLanguage.Mode;
            Options(Source,Sources);
            Options(Profile,[UiText.Quality,UiText.Balanced,UiText.Fast]);
            Options(Direction,[UiText.Follow,UiText.Original,UiText.Right,UiText.Inverted,UiText.Left]);
            Options(White,whiteModes.Select(v=>WhiteNames[v]).ToArray());
            var names=EditorNames;
            for(int i=0;i<4&&editorLabels[i]!=null;i++){
                editorLabels[i].Text=names[i];
                automatic[i].Content=UiText.Auto;
                apply[i].Content=parameters[i].Step>0?UiText.Apply:UiText.Unsupported;
                AutomationProperties.SetName(values[i],names[i]);
                AutomationProperties.SetName(automatic[i],names[i]+UiText.AutoSuffix);
                AutomationProperties.SetName(apply[i],UiText.Apply+" "+names[i]);
            }
        }finally{syncing=false;}
    }
    void TranslateLabels()
    {
        Title=UiText.Title;
        Subtitle.Text=UiText.Subtitle;
        Device.Text=UiText.Connecting;
        DevicesLabel.Text=UiText.Devices;
        BindingHelp.Text=UiText.Help;
        Forget.Content=UiText.Unbind;
        AutomationProperties.SetName(Source,UiText.Source);
        AutomationProperties.SetName(SizeBox,UiText.Resolution);
        AutomationProperties.SetName(Fps,UiText.Fps);
        PlayText.Text=session==null?UiText.Start:UiText.Stop;
        Hint.Text=UiText.Choose;
        LensName.Text=UiText.Lens;
        Lens.Content=UiText.Switch;
        AngleLabel.Text=UiText.Orientation;
        AutomationProperties.SetName(Direction,UiText.Orientation);
        WhiteLabel.Text=UiText.White;
        AutomationProperties.SetName(White,UiText.White);
        ModeLabel.Text=UiText.Mode;
        AutomationProperties.SetName(Profile,UiText.Profile);
        Refresh.Content=UiText.Refresh;
        FpsLabel.Text=UiText.Fps;
        RateLabel.Text=UiText.Rate;
        DelayLabel.Text=UiText.FrameDelay;
        DroppedLabel.Text=UiText.Dropped;
        Reset.Content=UiText.Reset;
        Export.Content=UiText.Export;
        Detail.Text=UiText.StartStats;
        Notice.Text=UiText.Notice;
    }
    void BuildEditors()
    {
        var names=EditorNames;
        for(int i=0;i<4;i++){
            int row=i;
            var g=new Grid{ColumnDefinitions=new("*,Auto"),RowDefinitions=new("Auto,Auto"),ColumnSpacing=9,RowSpacing=4};
            var title=editorLabels[i]=new TextBlock{Text=names[i],Classes={"dim"},MinHeight=24};
            var check=automatic[i]=new CheckBox{Content=UiText.Auto,MinHeight=24,Height=26,IsVisible=i==1||i==2};
            var number=values[i]=new NumericUpDown{FormatString="0",Increment=1,Minimum=0,Maximum=0,Value=0};
            var button=apply[i]=new Button{Content=UiText.Apply,MinWidth=68,IsEnabled=false};
            AutomationProperties.SetName(number,names[i]);AutomationProperties.SetName(check,names[i]+UiText.AutoSuffix);
            AutomationProperties.SetName(button,UiText.Apply+" "+names[i]);
            Grid.SetColumn(check,1);Grid.SetRow(number,1);Grid.SetColumn(button,1);Grid.SetRow(button,1);
            g.Children.Add(title);g.Children.Add(check);g.Children.Add(number);g.Children.Add(button);
            Editors.Children.Add(g);Grid.SetRow(g,i);
            check.IsCheckedChanged+=(_,_)=>number.IsEnabled=button.IsEnabled&&check.IsChecked!=true;
            button.Click+=async (_,_)=>await SetParameter(row);
        }
    }

    void Reflow()
    {
        bool narrow=ClientSize.Width<1000;
        if(compact!=narrow){
            compact=narrow;
            Shell.Margin=new Thickness(narrow?12:20,12);
            Body.ColumnSpacing=narrow?0:14;
            Body.RowSpacing=narrow?12:0;
            Body.ColumnDefinitions=new(narrow?"*,0":"*,326");
            Body.RowDefinitions=new(narrow?"1.25*,*":"*,0");
            Grid.SetColumn(LensPanel,narrow?0:1);Grid.SetRow(LensPanel,narrow?1:0);
            Editors.ColumnDefinitions=new(narrow?"*,*":"*");
            Editors.RowDefinitions=new(narrow?"Auto,Auto":"Auto,Auto,Auto,Auto");
            for(int i=0;i<4;i++){
                Grid.SetColumn(Editors.Children[i],narrow?i%2:0);Grid.SetRow(Editors.Children[i],narrow?i/2:i);
            }
            Subtitle.IsVisible=!narrow;
            Device.MaxWidth=narrow?165:300;
            ReportTools.Orientation=narrow?Orientation.Vertical:Orientation.Horizontal;
            ReportTools.Spacing=narrow?0:6;
        }
        Shell.RowSpacing=ClientSize.Height<690?7:12;
        StatsBox.Padding=new Thickness(14,ClientSize.Height<690?5:11);
        Fit();
    }

    // The encoder has already inserted margins for wide modes. Fit the whole video once.
    void Fit()
    {
        var bounds=Stage.Bounds;
        if(bounds.Width<1||bounds.Height<1)return;
        if(SizeBox.SelectedIndex<0)return;
        var (w,h)=Dimensions[SizeBox.SelectedIndex];
        double scale=Math.Min(bounds.Width/w,bounds.Height/h);
        Surface.Width=w*scale;Surface.Height=h*scale;
    }
    async void OnOpen(object? sender,EventArgs e)
    {
        Reflow();
        if(testing){await Test();return;}
        Poll();timer.Start();
        if(args.FirstOrDefault()=="--preview")await ChangeSession(true);
    }
    async void OnClosing(object? sender,WindowClosingEventArgs e)
    {
        if(quitting)return;
        if(session is null&&!changing){quitting=true;timer.Stop();return;}
        e.Cancel=true;
        if(closing)return;
        closing=true;timer.Stop();stop.Set();
        await ChangeSession(false);
        quitting=true;Dispatcher.UIThread.Post(Close);
    }
    void EnableControls()
    {
        bool busy=session!=null||changing||unbinding;
        Start.IsEnabled=!changing&&!unbinding;
        Forget.IsEnabled=!busy&&peer.Length>0&&(!connected||phone.StartsWith("idle "));
        Source.IsEnabled=Fps.IsEnabled=SizeBox.IsEnabled=!changing;
        Lens.IsEnabled=connected&&!loading&&!unbinding;
        Direction.IsEnabled=Lens.IsEnabled&&hasRoll&&!settingDirection&&!changing;
        Profile.IsEnabled=Lens.IsEnabled&&Fps.SelectedIndex==0&&SizeBox.SelectedIndex is 0 or 3 or 4 or 5;
        White.IsEnabled=Lens.IsEnabled&&whiteModes.Length>0;
        Refresh.IsEnabled=!loading&&!unbinding;
        for(int i=0;i<4;i++){
            var item=parameters[i];
            bool ok=Lens.IsEnabled&&item.Step>0&&(i!=3||parameters[2].Flags!=2);
            apply[i].IsEnabled=ok;
            automatic[i].IsEnabled=ok&&item.Caps==3;
            values[i].IsEnabled=ok&&automatic[i].IsChecked!=true;
        }
    }
    async void FormatChanged()
    {
        if(changing||closing||testing)return;
        Fit();EnableControls();
        if(session!=null)await ChangeSession(true);
        else RenderReport();
    }
    async Task ChangeSession(bool play)
    {
        await transition.WaitAsync();changing=true;EnableControls();
        try{
            ++revision;
            if(session!=null){
                stop.Set();await session;session=null;
                if(play)await Task.Delay(470);
            }
            Surface.IsVisible=false;Standby.IsVisible=true;
            Hint.Text=UiText.Stopped;PlayText.Text=UiText.Start;PlayIcon.Data=Geometry.Parse("M2,1 L17,10 L2,19 Z");
            if(!play||closing){RenderReport();return;}
            int id=revision,kind=SourceId,mode=Mode;
            stop.Reset();stats=default;Fit();RenderReport();
            Surface.IsVisible=true;
            for(int i=0;Surface.Handle==0&&i<100;i++)await Task.Delay(15);
            if(Surface.Handle==0||closing){Surface.IsVisible=false;Hint.Text=UiText.WindowError;return;}
            var target=Surface.Handle;
            PlayText.Text=UiText.Stop;PlayIcon.Data=Geometry.Parse("M0 0H16V16H0Z");
            Hint.Text=UiText.ConnectingPhone;
            session=Task.Run(()=>Engine.Run(target,stop,kind,mode,report=>{
                Dispatcher.UIThread.Post(()=>{
                    if(id!=revision||closing||session==null)return;
                    stats=report;RenderReport();
                });
            }));
            Observe(session,id);
        }finally{changing=false;transition.Release();EnableControls();}
    }
    async void Observe(Task<int> operation,int id)
    {
        int hr=await operation;
        if(id!=revision||closing||session!=operation)return;
        await ChangeSession(false);
        Hint.Text=hr switch {
            unchecked((int)0x800700aa)=>UiText.Busy,
            unchecked((int)0x8007048f)=>UiText.OfflineHelp,
            unchecked((int)0x80070005)=>Engine.ErrorStage()==0?UiText.CheckPair:UiText.Privacy,
            _=>UiText.Interrupted(hr)
        };
    }

    readonly Param[] parameters=new Param[4];
    static string Field(string message,string key)
    {
        var prefix=key+"=";
        return message.Split(' ').FirstOrDefault(f=>f.StartsWith(prefix,StringComparison.Ordinal))?[prefix.Length..]??"—";
    }
    async void Poll()
    {
        if(polling||quitting||closing||unbinding)return;
        polling=true;
        try{
            var result=await Task.Run(()=>Engine.Api("/status"));
            if(closing||quitting)return;
            bool before=connected,wasFront=phone.Contains(" front");
            bool changedDirection=Field(phone,"direction")!=Field(result,"direction");
            phone=result;connected=result.Length>0;
            bool front=phone.Contains(" front");
            RefreshBinding();
            string suffix=peer.Length>=8?"   ·   "+peer[..8]:"";
            Device.Text=connected?UiText.Authorized+suffix+(phone.StartsWith("idle")?UiText.Idle:UiText.Live):peer.Length>0?UiText.Bound+suffix+UiText.Offline:UiText.Unbound;
            Dot.Fill=Brush.Parse(connected?"#55DFD0":"#98A3B6");
            LensName.Text=connected?(front?UiText.Front:UiText.Rear):UiText.Lens;
            var angle=Field(phone,"angle");
            // Never renegotiate a live preview or override an explicitly selected format.
            if(preferNative&&!changing&&session==null&&angle is "0" or "90" or "180" or "270"){
                choosingNative=true;
                try{SizeBox.SelectedIndex=angle is "90" or "270"?4:3;}
                finally{choosingNative=false;}
            }
            AngleLabel.Text=Field(phone,"direction")=="auto"&&int.TryParse(angle,out _)?UiText.Angle+angle+"°":UiText.Orientation;
            if(connected&&(!before||front!=wasFront||(changedDirection&&!settingDirection)))LoadControls();
            EnableControls();RenderReport();
        }finally{polling=false;}
    }

    string confirmForget="";
    void RefreshBinding()
    {
        peer=Binding();
        if(peer!=confirmForget)confirmForget="";
        BindingHelp.Text=peer.Length==0?UiText.PairHelp:
            confirmForget.Length>0?UiText.ConfirmMessage:
            UiText.DeviceInfo(peer[..8]);
        Forget.IsVisible=peer.Length>0;
        Forget.Content=confirmForget.Length>0?UiText.Confirm:UiText.Unbind;
    }
    async Task ForgetAsync()
    {
        if(peer.Length==0||session!=null||unbinding)return;
        if(confirmForget!=peer){confirmForget=peer;RefreshBinding();return;}
        if(Binding()!=peer){RefreshBinding();return;}
        unbinding=true;EnableControls();
        try{
            var info=new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory,"SystemCamera.exe")){
                UseShellExecute=false,CreateNoWindow=true
            };
            info.ArgumentList.Add("forget");info.ArgumentList.Add(peer);
            using var process=Process.Start(info)!;
            await process.WaitForExitAsync();
            Notice.Text=process.ExitCode switch{
                0=>UiText.UnboundHelp,
                13=>UiText.RevokePhone,
                _=>UiText.UnbindError
            };
        }catch(Exception ex){Notice.Text=UiText.UnbindException+ex.Message;}
        finally{confirmForget="";unbinding=false;RefreshBinding();Poll();EnableControls();}
    }

    async Task Send(string path)
    {
        string result=await Task.Run(()=>Engine.Api(path));
        if(quitting)return;
        Notice.Text=result is "" or "invalid" or "unsupported"?UiText.RefreshHelp:UiText.Sent;
        await Task.Delay(700);Poll();LoadControls();
    }

    async void LoadControls()
    {
        if(quitting||closing||testing)return;
        if(loading){reload=true;return;}
        loading=true;EnableControls();
        int kind=SourceId;
        try{
            var found=new Param[4];Param roll=default;
            string white="",profile="";
            await Task.Run(()=>{
                if(Engine.ParameterCall(kind,2,0,0,out roll)!=0)roll=default;
                for(int i=0;i<3;i++){
                    if(Engine.ParameterCall(kind,Props[i],0,0,out found[i])!=0)found[i]=default;
                }
                var ev=Engine.Api("/param/ev").Split(' ');
                if(ev.Length==7)found[3]=new(){Min=int.Parse(ev[0]),Max=int.Parse(ev[1]),Step=int.Parse(ev[2]),Value=int.Parse(ev[5]),Flags=2};
                white=Engine.Api("/param/wb");profile=Engine.Api("/mode");
            });
            if(quitting||kind!=SourceId)return;
            syncing=true;
            hasRoll=roll.Step==90&&roll.Caps==3;
            Direction.SelectedIndex=!hasRoll?-1:roll.Flags==1?0:1+((roll.Value+360)%360)/90;
            for(int i=0;i<4;i++){
                var x=parameters[i]=found[i];
                automatic[i].IsChecked=x.Flags==1;
                values[i].Minimum=decimal.MinValue;
                values[i].Maximum=x.Max;values[i].Minimum=x.Min;
                values[i].Increment=Math.Max(1,x.Step);
                values[i].Value=x.Step>0?x.Value:null;
                apply[i].Content=x.Step>0?UiText.Apply:UiText.Unsupported;
            }
            var modes=white.Split(' ',StringSplitOptions.RemoveEmptyEntries);
            whiteModes=modes.Skip(1).Select(int.Parse).Where(x=>x>0&&x<WhiteNames.Length).ToArray();
            White.ItemsSource=whiteModes.Select(v=>WhiteNames[v]).ToArray();
            White.SelectedIndex=modes.Length>1?Array.IndexOf(whiteModes,int.Parse(modes[0])):-1;
            if(int.TryParse(profile,out int value)&&value is >=0 and <=2)Profile.SelectedIndex=value;
        }catch(Exception e){Notice.Text=UiText.ReadError+e.Message;}
        finally{syncing=false;loading=false;EnableControls();if(reload){reload=false;LoadControls();}}
    }

    async Task SetParameter(int i)
    {
        int kind=SourceId,flags=automatic[i].IsChecked==true?1:2;
        if(values[i].Value is not decimal n||n<parameters[i].Min||n>parameters[i].Max||n!=decimal.Truncate(n)){
            Notice.Text=UiText.Range(parameters[i].Min, parameters[i].Max);return;
        }
        int value=(int)n;apply[i].IsEnabled=false;
        bool ok=await Task.Run(()=>{
            if(i==3){
                var reply=Engine.Api($"/param/ev/{value}/2").Split(' ');
                return reply.Length==7&&reply[5]==value.ToString();
            }
            return Engine.ParameterCall(kind,Props[i],value,flags,out var p)==0&&p.Flags==flags&&(flags==1||p.Value==value);
        });
        Notice.Text=ok?UiText.Verified:UiText.ApplyError;
        LoadControls();
    }

    void RenderReport()
    {
        var r=stats;bool direct=SourceId==2;
        DelayLabel.Text=direct?UiText.CaptureDelay:UiText.FrameDelay;
        if(session==null||r.Frames==0){
            Rate.Text=Bitrate.Text=Delay.Text=Dropped.Text="—";Detail.Text=UiText.StartStats;return;
        }
        if(!connected||r.Live==0){
            Rate.Text=Bitrate.Text=Delay.Text=Dropped.Text="—";
            Detail.Text=peer.Length==0?UiText.PairMany:!connected?UiText.Disconnected:UiText.Waiting;
            return;
        }
        Rate.Text=$"{r.Fps10/10.0:F1} fps";
        Bitrate.Text=int.TryParse(Field(phone,"kbps"),out var kb)?$"{kb/1000.0:F2} Mbps":"—";
        Delay.Text=r.Count>0?$"{r.Median} ms":"—";Dropped.Text=Field(phone,"skip");
        string decode=direct?(r.Decoder==1?UiText.Gpu:UiText.Software):UiText.NoDecoder;
        string timing=r.Count>0?UiText.Samples(r.Count, r.P95):UiText.NoSamples;
        string transit=r.Transit<0?UiText.NoTransit:UiText.Transit(r.Transit);
        string stages=direct?UiText.Stages(r.Encode, transit, r.Decode):UiText.NoCapture;
        Detail.Text=UiText.Detail(decode, stages, r.Draw, r.Skip, timing);
    }

    async Task ExportAsync()
    {
        string report=UiText.Report(DateTime.Now, Device.Text, Source.SelectedItem, SizeBox.SelectedItem, Fps.SelectedItem, phone, Rate.Text, Bitrate.Text, DelayLabel.Text, Delay.Text, Dropped.Text, Detail.Text);
        try{
            var file=await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions{
                Title=UiText.ExportTitle,SuggestedFileName=$"AirLens-{DateTime.Now:yyyyMMdd-HHmmss}.txt",DefaultExtension="txt",
                FileTypeChoices=[FilePickerFileTypes.TextPlain]
            });
            if(file==null)return;
            await using var stream=await file.OpenWriteAsync();stream.SetLength(0);
            await stream.WriteAsync(Encoding.UTF8.GetBytes(report));Notice.Text=UiText.Saved+file.Name;
        }catch(Exception ex){Notice.Text=UiText.ExportFailed+ex.Message;}
    }

    async Task Test()
    {
        int result=1;
        try{
            await Task.Delay(300);
            if(args[0]=="layout"){
                Width=int.Parse(args[2]);Height=int.Parse(args[3]);Opacity=0;
                await Task.Delay(400);
                using var bitmap=new RenderTargetBitmap(new PixelSize((int)ClientSize.Width,(int)ClientSize.Height),new Vector(96,96));
                bitmap.Render(Shell);bitmap.Save(args[1],PngBitmapEncoderOptions.Default);
                result=0;
            }else if(args[0]=="smoke"){
                Engine.ResetStats();result=Mode==9&&Source.SelectedIndex==0?0:1;
            }else{
                int n=int.Parse(args[4]);int mode=Mode,kind=SourceId;
                Surface.IsVisible=true;Fit();await Task.Delay(300);
                var target=Surface.Handle;
                if(target==0)throw new Exception("native surface unavailable");
                Stats r=default;
                int hr=await Task.Run(()=>Engine.Run(target,stop,kind,mode,s=>r=s,n));
                File.WriteAllText(args[1],$"source={kind} mode={mode} hr={hr:X8} frames={r.Frames} fps={r.Fps10/10.0:F1} changes={r.Changes} live={r.Live} decoder={r.Decoder} skipped={r.Skip} encode={r.Encode} transit={r.Transit} decode={r.Decode} viewport={Surface.Bounds.Size} scale={RenderScaling}");
                result=hr==0&&r.Live==1&&(kind!=2||Math.Abs((long)r.Transit)<10000)?0:1;
            }
        }catch(Exception ex){if(args.Length>1)File.WriteAllText(args[1]+".log",ex.ToString());}
        ((Avalonia.Controls.ApplicationLifetimes.IClassicDesktopStyleApplicationLifetime)Application.Current!.ApplicationLifetime!).Shutdown(result);
    }
}
