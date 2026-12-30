using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using Avalonia.Controls;
using Avalonia.Platform;

namespace AirLens;

[StructLayout(LayoutKind.Sequential)]
internal struct Param
{
    public int Min, Max, Step, Default, Caps, Value, Flags;
}

[StructLayout(LayoutKind.Sequential)]
internal struct Stats
{
    public int Frames, Fps10, Decoder, Skip, Median, P95, Count, Delay, Encode, Transit, Decode, Draw, Changes, Live;
}

internal static unsafe partial class Engine
{
    const string Dll="AirLens-Engine.dll";
    [LibraryImport(Dll)] internal static partial int ParameterCall(int source,int prop,int value,int flags,out Param result);
    [LibraryImport(Dll)] internal static partial void ResetStats();
    [LibraryImport(Dll)] internal static partial int ErrorStage();
    [LibraryImport(Dll, StringMarshalling=StringMarshalling.Utf16)]
    private static partial int Request(string path,byte* result,int length);
    [LibraryImport(Dll)] private static partial int RunPreview(nint target,nint stop,int source,int mode,
        delegate* unmanaged[Stdcall]<Stats*,void> callback,int limit);

    // Engine.cpp invokes Notify synchronously, on the capture worker itself.
    [ThreadStatic] static Action<Stats>? notify;
    [UnmanagedCallersOnly(CallConvs=[typeof(CallConvStdcall)])]
    static void Receive(Stats* data)
    {
        try { notify?.Invoke(*data); }
        catch (Exception e) { System.Diagnostics.Debug.WriteLine(e); }
    }

    public static int Run(nint target,ManualResetEvent stop,int source,int mode,Action<Stats> update,int limit=0)
    {
        notify=update;
        try { return RunPreview(target,stop.SafeWaitHandle.DangerousGetHandle(),source,mode,&Receive,limit); }
        finally { notify=null; GC.KeepAlive(stop); }
    }

    public static string Api(string path)
    {
        byte* result=stackalloc byte[2048];
        int n=Request(path,result,2048);
        return n>0 && n<2048 ? Encoding.UTF8.GetString(result,n) : "";
    }
}

public sealed class VideoHost:NativeControlHost
{
    public nint Handle { get; private set; }
    protected override IPlatformHandle CreateNativeControlCore(IPlatformHandle parent)
    {
        var hwnd=base.CreateNativeControlCore(parent);
        Handle=hwnd.Handle;
        return hwnd;
    }

    protected override void DestroyNativeControlCore(IPlatformHandle control)
    {
        Handle=0;
        base.DestroyNativeControlCore(control);
    }
}
