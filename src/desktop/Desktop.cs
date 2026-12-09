using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;

internal static class Desktop {
    // Load only the packaged native controller and system dependencies.
    [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern IntPtr LoadLibraryEx(string path,IntPtr file,uint flags);
    [DllImport("kernel32")] static extern bool SetDefaultDllDirectories(uint paths);
    [DllImport("controller.dll")] static extern bool DesktopOpen(IntPtr owner);
    [DllImport("controller.dll")] static extern int DesktopState();
    [DllImport("controller.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern void DesktopAction(int id,string friend);
    [DllImport("controller.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern void DesktopText(int id,StringBuilder text,int length);
    [DllImport("controller.dll")] static extern void DesktopDispose();

    static Window window;
    static readonly DispatcherTimer timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(120)};
    static int previous=-1;
    static bool previouslyLinked;
    static bool opened, quitting;
    static T Find<T>(string name) where T:class {return (T)window.FindName(name);}
    static void Show(string name,bool value){Find<FrameworkElement>(name).Visibility=value?Visibility.Visible:Visibility.Collapsed;}
    static string Read(int id){var b=new StringBuilder(512); DesktopText(id,b,b.Capacity);return b.ToString();}
    static void Text(string name,string value){var t=Find<TextBlock>(name);if(t.Text!=value)t.Text=value;}
    static void Run(int action){
        DesktopAction(action,action==221||action==115||action==116?Find<TextBox>("Friend").Text.Trim():null);
        Refresh();
    }
    static void Click(string name,int action){Find<Button>(name).Click+=(s,e)=>Run(action);}
    static void Refresh(){
        if(!opened)return;
        int state=DesktopState(), page=state&15;
        bool busy=(state&16)!=0, linked=(state&32)!=0, stopping=(state&64)!=0;
        if(quitting&&!busy){window.Close();return;}
        string own=Read(111);
        if(Find<TextBox>("Mine").Text!=own)Find<TextBox>("Mine").Text=own;
        Text("TitleText",Read(110));Text("Help",Read(224));Text("Status",Read(117));
        Text("Role",Read(212));Text("Route",Read(226));
        Show("Fetch",own.Length==0); Show("Busy",busy&&!linked&&!stopping);
        Find<ProgressBar>("Busy").IsIndeterminate=busy&&!linked&&!stopping&&SystemParameters.ClientAreaAnimation;
        Find<Button>("Settings").IsEnabled=!busy;Find<Button>("Fetch").IsEnabled=!busy;
        Find<Button>("Copy").IsEnabled=own.Length>0;Find<Button>("Next").IsEnabled=!busy&&own.Length>0;
        Find<Button>("Stop").IsEnabled=!stopping;
        if(previous!=page || previouslyLinked!=linked){
            string[] pages={"Setup","Codes","Roles","Play"};
            for(int i=0;i<pages.Length;i++)Show(pages[i],i==page);
            Text("Stage",new[]{"Подготовка","Приглашение","Выбор роли","Связь с другом"}[page]);
            if(SystemParameters.ClientAreaAnimation){
                var panel=Find<StackPanel>("Panel");
                var duration=new Duration(TimeSpan.FromMilliseconds(240));
                var slide=new DoubleAnimation(14,0,duration){EasingFunction=new CubicEase{EasingMode=EasingMode.EaseOut}};
                panel.RenderTransform.BeginAnimation(TranslateTransform.XProperty,slide);
                panel.BeginAnimation(UIElement.OpacityProperty,new DoubleAnimation(0.25,1,duration));
            }
            previous=page;previouslyLinked=linked;
        }
        if(busy)timer.Start();else timer.Stop();
    }
    [STAThread] static int Main(){
        try{
            if(!SetDefaultDllDirectories(0x800)||LoadLibraryEx(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"runtime","controller.dll"),IntPtr.Zero,0x900)==IntPtr.Zero)
                throw new IOException("Распакуйте архив целиком, включая папку runtime.");
            using(var xaml=Assembly.GetExecutingAssembly().GetManifestResourceStream("Shell.xaml"))
                window=(Window)XamlReader.Load(xaml);
            Click("Copy",113); Click("Fetch",112);Click("Next",221);Click("Import",223);
            Click("Host",115); Click("Join",116);Click("Back",222);Click("Stop",118);
            Find<Button>("Paste").Click+=(s,e)=>{
                try{string code=Clipboard.GetText().Trim();
                    if(code.Length==32)Find<TextBox>("Friend").Text=code;
                    else Text("Status","Скопируйте код из окна друга: в нём 32 символа.");}
                catch(ExternalException){Text("Status","Буфер обмена занят. Попробуйте ещё раз.");}
            };
            var settings=Find<Button>("Settings");
            var menu=new ContextMenu();
            foreach(var item in new[]{Tuple.Create("Загрузить настройки из файла…",223),Tuple.Create("Дополнительно: параметры EOS…",101)}){
                var entry=new MenuItem{Header=item.Item1};int action=item.Item2;
                entry.Click+=(s,e)=>Run(action);menu.Items.Add(entry);
            }
            settings.Click+=(s,e)=>{menu.PlacementTarget=settings;menu.IsOpen=true;};
            foreach(string name in new[]{"Host","Join","Next","Import","Copy","Paste","Settings","Back","Fetch","Stop"}){
                Button button=Find<Button>(name);
                var lift=new TranslateTransform();
                button.RenderTransform=lift;
                button.MouseEnter+=(s,e)=>{if(SystemParameters.ClientAreaAnimation)
                    lift.BeginAnimation(TranslateTransform.YProperty,new DoubleAnimation(-2,TimeSpan.FromMilliseconds(130)));};
                button.MouseLeave+=(s,e)=>{if(SystemParameters.ClientAreaAnimation)
                    lift.BeginAnimation(TranslateTransform.YProperty,new DoubleAnimation(0,TimeSpan.FromMilliseconds(130)));
                    else lift.BeginAnimation(TranslateTransform.YProperty,null);};
            }
            timer.Tick+=(s,e)=>Refresh();
            window.ContentRendered+=(s,e)=>{
                if(opened)return;
                opened=DesktopOpen(new WindowInteropHelper(window).Handle);
                if(!opened){MessageBox.Show("Не удалось открыть модуль управления.");window.Close();return;}
                Refresh();

            };
            window.Closing+=(s,e)=>{
                if(opened&&(DesktopState()&16)!=0){
                    e.Cancel=true;if(!quitting){quitting=true;Run(118);}timer.Start();
                }
            };
            window.ShowDialog();
            timer.Stop();if(opened)DesktopDispose();return 0;
        }catch(Exception e){
            MessageBox.Show("Не удалось открыть компаньон. "+e.GetBaseException().Message,"Saints Row 2");return 1;
        }
    }
}
