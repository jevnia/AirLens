using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;

namespace AirLens;

public sealed class App:Application
{
    [STAThread]
    public static int Main(string[] args)
    {
        return AppBuilder.Configure<App>().UseWin32().UseSkia().UseHarfBuzz()
            .With(new Win32PlatformOptions { RenderingMode=[Win32RenderingMode.Software] })
            .StartWithClassicDesktopLifetime(args);
    }
    public override void Initialize()
    {
        Styles.Add(new FluentTheme());
        RequestedThemeVariant=ThemeVariant.Dark;
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if(ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
            desktop.MainWindow=new Center(desktop.Args??[]);
        base.OnFrameworkInitializationCompleted();
    }
}
