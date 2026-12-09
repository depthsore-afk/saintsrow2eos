using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;

internal static class Desktop {
    // Load only the packaged native controller and system dependencies.
    [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern IntPtr LoadLibraryEx(string path,IntPtr file,uint flags);
    [DllImport("kernel32",CharSet=CharSet.Unicode,ExactSpelling=true)] static extern IntPtr AddDllDirectory(string path);
    [DllImport("kernel32")] static extern bool SetDefaultDllDirectories(uint paths);
    [DllImport("controller.dll")] static extern bool DesktopOpen(IntPtr owner);
    [DllImport("controller.dll")] static extern int DesktopState();
    [DllImport("controller.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern void DesktopAction(int id,string friend);
    [DllImport("controller.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern void DesktopText(int id,StringBuilder text,int length);
    [DllImport("controller.dll")] static extern void DesktopDispose();

    static Window window;
    const int StateChanged=0x8000+47;
    static HwndSource source;
    static readonly Brush InactiveStep=new SolidColorBrush(Color.FromRgb(103,85,111));
    static int previous=-1;
    static bool previouslyLinked;
    static bool opened, quitting;
    static int visibleState=-1;
    static T Find<T>(string name) where T:class {return (T)window.FindName(name);}
    static void Show(string name,bool value){Find<FrameworkElement>(name).Visibility=value?Visibility.Visible:Visibility.Collapsed;}
    static string Read(int id){var b=new StringBuilder(512); DesktopText(id,b,b.Capacity);return b.ToString();}
    static void Text(string name,string value){var t=Find<TextBlock>(name);if(t.Text!=value)t.Text=value;}
    static void Run(int action){
        DesktopAction(action,action==221||action==115||action==116?Find<TextBox>("Friend").Text.Trim():null);
        Refresh();
    }
    static void Click(string name,int action){Find<Button>(name).Click+=(s,e)=>Run(action);}
    static void ValidateCode(){
        if(!opened || (visibleState&15)!=1)return;
        string value=Find<TextBox>("Friend").Text.Trim();
        string own=Find<TextBox>("Mine").Text;
        string problem=InviteCode.Problem(value,own);
        Text("Hint",problem ?? "");
        Show("Hint",value.Length>0 && problem!=null);
        Find<Button>("Next").IsEnabled=problem==null && own.Length>0 && (visibleState&16)==0;
    }
    static IntPtr StateMessage(IntPtr hwnd,int message,IntPtr wp,IntPtr lp,ref bool handled){
        if(message==StateChanged && opened){
            window.Dispatcher.BeginInvoke(DispatcherPriority.Background,new Action(Refresh));
            handled=true;
        }
        return IntPtr.Zero;
    }
    static void Refresh(){
        if(!opened)return;
        int state=DesktopState(), page=state&15;
        bool busy=(state&16)!=0, linked=(state&32)!=0, stopping=(state&64)!=0;
        visibleState=state;
        if(quitting&&!busy){window.Close();return;}
        string own=Read(111);
        if(Find<TextBox>("Mine").Text!=own)Find<TextBox>("Mine").Text=own;
        Text("TitleText",Read(110));Text("Help",Read(224));Text("Status",Read(117));
        Text("Role",Read(212));Text("Route",Read(226));
        Show("Fetch",own.Length==0); Show("Busy",busy&&!linked&&!stopping);
        Find<ProgressBar>("Busy").IsIndeterminate=busy&&!linked&&!stopping&&SystemParameters.ClientAreaAnimation;
        Find<Button>("Settings").IsEnabled=!busy;Find<Button>("Fetch").IsEnabled=!busy;
        Find<Button>("Copy").IsEnabled=own.Length>0;ValidateCode();
        Find<Button>("Stop").IsEnabled=!stopping;
        if(previous!=page || previouslyLinked!=linked){
            string[] pages={"Setup","Codes","Roles","Play"};
            for(int i=0;i<pages.Length;i++)Show(pages[i],i==page);
            for(int i=0;i<4;i++)Find<Border>("Step"+i).Background=i<=page?(Brush)window.FindResource("Gold"):InactiveStep;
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

    }
    [STAThread] static int Main(){
        try{
            if(!SetDefaultDllDirectories(0xC00) || AddDllDirectory(AppContext.BaseDirectory)==IntPtr.Zero)throw new IOException("Не удалось настроить загрузку библиотек Windows.");
            IntPtr controller=LoadLibraryEx(Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,"..","controller.dll")),IntPtr.Zero,0x900);
            if(controller==IntPtr.Zero)
                throw new IOException("Распакуйте архив целиком, включая папку runtime.");
            NativeLibrary.SetDllImportResolver(typeof(Desktop).Assembly,(name,asm,paths)=>name=="controller.dll"?controller:IntPtr.Zero);
            var app=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
            app.Resources.MergedDictionaries.Add(new ResourceDictionary {
                Source=new Uri("pack://application:,,,/PresentationFramework.Fluent;component/Themes/Fluent.Dark.xaml")
            });
            window=new CoopWindow();
            Find<TextBox>("Friend").TextChanged+=(s,e)=>ValidateCode();
            Find<TextBox>("Friend").KeyDown+=(s,e)=>{
                if(e.Key==Key.Return && Find<Button>("Next").IsEnabled){e.Handled=true;Run(221);}
            };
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

            window.ContentRendered+=(s,e)=>{
                if(opened)return;
                source=(HwndSource)PresentationSource.FromVisual(window);
                source.AddHook(StateMessage);
                opened=DesktopOpen(source.Handle);
                if(!opened){MessageBox.Show("Не удалось открыть модуль управления.");window.Close();return;}
                Refresh();

            };
            window.Closing+=(s,e)=>{
                if(opened&&(DesktopState()&16)!=0){
                    e.Cancel=true;if(!quitting){quitting=true;Run(118);}
                }
            };
            window.ShowDialog();
            if(source!=null && !source.IsDisposed)source.RemoveHook(StateMessage);
            if(opened){opened=false;DesktopDispose();}
            app.Shutdown();return 0;
        }catch(Exception e){
            MessageBox.Show("Не удалось открыть компаньон. "+e.GetBaseException().Message,"Saints Row 2");return 1;
        }
    }
}
