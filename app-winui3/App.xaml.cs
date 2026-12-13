using Microsoft.UI.Xaml;
using System.Threading;

namespace MigotoStudio;

public partial class App : Application
{
    private Window? _window;
    private static Mutex? _instanceMutex;

    public App()
    {
        this.InitializeComponent();
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _instanceMutex = new Mutex(true, "Local\\MigotoStudio_App_Mutex_v1", out bool createdNew);
        if (!createdNew)
        {
            Exit();
            return;
        }
        _window = new MainWindow();
        _window.Activate();
    }
}
