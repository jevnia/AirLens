using System;
using System.Diagnostics;
using System.IO;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyProduct("AirLens")]
[assembly: AssemblyCompany("AirLens")]
[assembly: AssemblyVersion("1.0.1.0")]
[assembly: AssemblyFileVersion("1.0.1.0")]
[assembly: AssemblyInformationalVersion("1.0.1")]
#if UNINSTALLER
[assembly: AssemblyTitle("AirLens Uninstaller")]
#else
[assembly: AssemblyTitle("AirLens Setup")]
#endif
class Setup {
    static string L10n(string chinese,string english){return AirLens.UiLanguage.Chinese?chinese:english;}
    const string mf="{BBACC781-9F24-4B2D-85E7-465723D77264}", ds="{FD711A34-769B-451C-ACE9-31A1626E4599}";
    const string classes=@"SOFTWARE\Classes\CLSID\";
    const string category=classes+@"{860BB310-5D01-11D0-BD3B-00A0C911CE86}\Instance\"+ds;
    static readonly string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"AirLens");
    static string PathFor(string file){return Path.Combine(folder,file);}
    static readonly string[] files={"AirLensMF.dll","SystemCamera.exe","AirLens-Control.exe","AirLens-Uninstall.exe","AirLens-Engine.dll","AirLens-Preview.exe","av_libglesv2.dll","libHarfBuzzSharp.dll","libSkiaSharp.dll"};
    static string Versioned(string file){
        if(file=="AirLensMF.dll")return "AirLensMF-1.0.1.dll";
        return file;
    }
    static readonly string[] retired={"","-2.1.1","-2.3","-2.4","-3.0","-3.2","-3.3","-3.4.1","-3.5","-1.0.0"};
    static RegistryKey machine=Registry.LocalMachine;
    static int Run(string exe,string args,bool elevate){
        var si=new ProcessStartInfo(exe,args){UseShellExecute=elevate,CreateNoWindow=true,WindowStyle=ProcessWindowStyle.Hidden};
        if(elevate)si.Verb="runas";
        using(var process=Process.Start(si)){process.WaitForExit();return process.ExitCode;}
    }
    static void Check(string id,string file){
        using(var k=machine.OpenSubKey(classes+id+@"\InprocServer32")){
            if(k==null)return;
            string path=k.GetValue("") as string;
            if(String.Equals(path,PathFor(Versioned(file)),StringComparison.OrdinalIgnoreCase))return;
            foreach(string suffix in retired)
                if(String.Equals(path,PathFor(Path.GetFileNameWithoutExtension(file)+suffix+".dll"),StringComparison.OrdinalIgnoreCase))return;
            throw new InvalidOperationException(L10n("COM 类已占用","COM class already in use"));
        }
    }
    [System.Runtime.InteropServices.DllImport("kernel32.dll",CharSet=System.Runtime.InteropServices.CharSet.Unicode,SetLastError=true)]
    static extern bool MoveFileEx(string existing,string destination,int flags);
    static void DeleteOld(string path){
        if(!File.Exists(path)||(File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)return;
        try{File.Delete(path);return;}
        catch(IOException){}
        catch(UnauthorizedAccessException){}
        // Windows Frame Server can retain the retired binary after COM unregistration.
        // Do not terminate client applications or the system service.
        if(!File.Exists(path))return;
        // Never leave a delayed deletion targeting a future reinstall of the same name.
        var tomb=Path.Combine(Path.GetDirectoryName(path),".AirLens-"+Guid.NewGuid().ToString("N")+".pending");
        try{File.Move(path,tomb);path=tomb;}
        catch(IOException){}
        catch(UnauthorizedAccessException){}
        if(!MoveFileEx(path,null,4))throw new System.ComponentModel.Win32Exception(System.Runtime.InteropServices.Marshal.GetLastWin32Error());
        deferred=true;
    }
    static void RetireFilters(){
        using(var k=machine.OpenSubKey(category)){
            if(k!=null&&!String.Equals(k.GetValue("CLSID") as string,ds,StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException(L10n("摄像头类已占用","Camera class already in use"));
        }
        foreach(var key in new[]{category,classes+ds+@"\InprocServer32",classes+ds})machine.DeleteSubKey(key,false);
        foreach(var suffix in retired){
            DeleteOld(PathFor("AirLensDS"+suffix+".dll"));
            DeleteOld(PathFor("AirLensMF"+suffix+".dll"));
        }
    }
    // Only the explicit migration command removes the old local prototype.
    static void CleanPaperLens(){
        const string id=classes+@"{A46EAD11-9F24-4B2D-85E7-465723D77264}";
        var dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"PaperLens");
        var path=Path.Combine(dir,"PaperLensMF.dll");
        if(Directory.Exists(dir)&&(File.GetAttributes(dir)&FileAttributes.ReparsePoint)!=0)throw new IOException("Unexpected link");
        using(var k=machine.OpenSubKey(id+@"\InprocServer32")){
            if(k==null)return;
            if(!String.Equals((string)k.GetValue(""),path,StringComparison.OrdinalIgnoreCase))throw new IOException("Unexpected class");
        }
        machine.DeleteSubKey(id+@"\InprocServer32",false);machine.DeleteSubKey(id,false);
        using(var k=machine.OpenSubKey(@"SOFTWARE\PaperLens",true)){if(k!=null)k.DeleteValue("Address",false);}
        DeleteOld(path);
    }
    static string shortcut=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonPrograms),"AirLens.lnk");
    static void StartMenu(bool remove){
        if(File.Exists(shortcut)&&(File.GetAttributes(shortcut)&FileAttributes.ReparsePoint)!=0)return;
        dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
        dynamic link=shell.CreateShortcut(shortcut);
        string exe=PathFor("AirLens-Control.exe");
        if(File.Exists(shortcut)&&!String.Equals(link.TargetPath as string,exe,StringComparison.OrdinalIgnoreCase))return;
        if(remove){if(File.Exists(shortcut))File.Delete(shortcut);return;}
        link.TargetPath=exe;link.WorkingDirectory=folder;link.IconLocation=exe+",0";
        link.Description=L10n("AirLens 无线摄像头控制中心","AirLens Wireless Camera Control Center");link.Save();
    }
    static void Register(string id,string file){
        using(var k=machine.CreateSubKey(classes+id+@"\InprocServer32")){
            k.SetValue("",PathFor(Versioned(file)));k.SetValue("ThreadingModel","Both");
        }
    }
    static void Install(bool centerOnly=false){
        Directory.CreateDirectory(folder);
        foreach(var file in files){
            if(centerOnly&&(file==files[0]||file=="SystemCamera.exe"||file=="AirLens-Preview.exe"))continue;
            string dest=PathFor(Versioned(file));
            if(File.Exists(dest)&&(File.GetAttributes(dest)&FileAttributes.ReparsePoint)!=0)throw new IOException("Unexpected link");
            {
                using(var src=Assembly.GetExecutingAssembly().GetManifestResourceStream(file)){
                    if(File.Exists(dest)){
                        using(var current=File.OpenRead(dest))
                        using(var digest=System.Security.Cryptography.SHA256.Create()){
                            if(Convert.ToBase64String(digest.ComputeHash(current))==Convert.ToBase64String(digest.ComputeHash(src)))continue;
                        }
                        src.Position=0;
                    }
                    using(var output=File.Create(dest))src.CopyTo(output);
                }
            }
        }
        if(!centerOnly){
            // Only the dedicated binding is writable by the service and installation owner.
            var sid=(SecurityIdentifier)new NTAccount(@"NT SERVICE\FrameServer").Translate(typeof(SecurityIdentifier));
            using(var key=machine.CreateSubKey(@"SOFTWARE\AirLens\Connection")){
                var acl=key.GetAccessControl();
                acl.SetAccessRule(new RegistryAccessRule(sid,RegistryRights.SetValue,AccessControlType.Allow));
                acl.SetAccessRule(new RegistryAccessRule(WindowsIdentity.GetCurrent().User,RegistryRights.SetValue,AccessControlType.Allow));
                key.SetAccessControl(acl);
                if(key.GetValue("Binding")==null){
                    string binding="none";
                    using(var old=machine.OpenSubKey(@"SOFTWARE\AirLens")){
                        string pin=old.GetValue("ServerPin") as string;
                        string device=old.GetValue("Device") as string;
                        Guid parsed;
                        if(!String.IsNullOrEmpty(pin)){
                            if(!Guid.TryParseExact(device,"D",out parsed)||!System.Text.RegularExpressions.Regex.IsMatch(pin,@"\A[0-9a-f]{64}\z"))
                                throw new InvalidDataException(L10n("旧版绑定数据异常，已停止迁移。","Invalid legacy pairing data. Migration stopped."));
                            binding=parsed.ToString("D")+"|"+pin;
                        }
                    }
                    key.SetValue("Binding",binding);
                }
            }
            if(Run(PathFor("SystemCamera.exe"),"provision",false)!=0)
                throw new InvalidOperationException(L10n("无法配置电脑身份。","Could not configure this computer’s identity."));
            Register(mf,"AirLensMF.dll");
            RetireFilters();
            DeleteOld(PathFor("AirLens-Setup.exe"));
            RegisterUninstall();
        }
        StartMenu(false);
    }
    const string arp=@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AirLens";
    const string uninstall="AirLens-Uninstall.exe";
    static void RegisterUninstall(){
        using(var key=machine.CreateSubKey(arp)){
            key.SetValue("DisplayName","AirLens");
            key.SetValue("DisplayVersion","1.0.1");
            key.SetValue("Publisher","AirLens");
            key.SetValue("InstallLocation",folder);
            key.SetValue("DisplayIcon",PathFor("AirLens-Control.exe")+",0");
            key.SetValue("UninstallString","\""+PathFor(uninstall)+"\"");
            key.SetValue("NoModify",1);
            key.SetValue("NoRepair",1);
            long bytes=0;
            foreach(var file in files)bytes+=new FileInfo(PathFor(Versioned(file))).Length;
            key.SetValue("EstimatedSize",(int)((bytes+1023)/1024));
        }
    }
    static void RemoveEmptyKey(string path){
        using(var k=machine.OpenSubKey(path)){
            if(k==null||k.SubKeyCount!=0||k.ValueCount!=0)return;
        }
        machine.DeleteSubKey(path,false);
    }
    static void RemoveEmptyFolder(string path){
        if(Directory.Exists(path)&&(File.GetAttributes(path)&FileAttributes.ReparsePoint)==0&&
            Directory.GetFileSystemEntries(path).Length==0)Directory.Delete(path,false);
    }
    [System.Runtime.InteropServices.DllImport("ncrypt.dll",CharSet=System.Runtime.InteropServices.CharSet.Unicode,ExactSpelling=true)]
    static extern int NCryptOpenStorageProvider(out IntPtr provider,string name,int flags);
    [System.Runtime.InteropServices.DllImport("ncrypt.dll",CharSet=System.Runtime.InteropServices.CharSet.Unicode,ExactSpelling=true)]
    static extern int NCryptOpenKey(IntPtr provider,out IntPtr key,string name,int legacy,int flags);
    [System.Runtime.InteropServices.DllImport("ncrypt.dll")]
    static extern int NCryptFreeObject(IntPtr handle);
    [System.Runtime.InteropServices.DllImport("ncrypt.dll")]
    static extern int NCryptDeleteKey(IntPtr key,int flags);
    static void RemoveIdentity(){
        IntPtr provider,key;
        int rc=NCryptOpenStorageProvider(out provider,"Microsoft Software Key Storage Provider",0);
        if(rc!=0)throw new IOException("CNG "+rc.ToString("X8"));
        try{
            rc=NCryptOpenKey(provider,out key,"AirLens.Wireless.3",0,0x20|0x40);
            if(rc==unchecked((int)0x80090016)||rc==unchecked((int)0x80090011))return;
            if(rc!=0)throw new IOException("CNG "+rc.ToString("X8"));
            rc=NCryptDeleteKey(key,0x40);
            if(rc!=0){NCryptFreeObject(key);throw new IOException("CNG "+rc.ToString("X8"));}
        }finally{NCryptFreeObject(provider);}
    }
    static bool deferred;
    static int Remove(){
        RetireFilters();
        StartMenu(true);
        foreach(var key in new[]{classes+mf+@"\InprocServer32",classes+mf})machine.DeleteSubKey(key,false);
        RemoveIdentity();
        machine.DeleteSubKey(@"SOFTWARE\AirLens\Connection",false);
        using(var k=machine.OpenSubKey(@"SOFTWARE\AirLens",true)){
            if(k!=null)foreach(var value in new[]{"Address","Device","ServerPin"})k.DeleteValue(value,false);
        }
        RemoveEmptyKey(@"SOFTWARE\AirLens");
        RemoveEmptyKey(@"SOFTWARE\PaperLens");
        RemoveEmptyFolder(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"PaperLens"));
        using(var k=machine.OpenSubKey(arp)){
            if(k!=null&&String.Equals(k.GetValue("InstallLocation") as string,folder,StringComparison.OrdinalIgnoreCase))
                machine.DeleteSubKey(arp,false);
        }
        foreach(string file in files)DeleteOld(PathFor(Versioned(file)));
        DeleteOld(PathFor("AirLens-Setup.exe"));
        RemoveEmptyFolder(folder);
        if(deferred&&Directory.Exists(folder))MoveFileEx(folder,null,4);
        return deferred?3010:0;
    }
    static int Uninstall(){
        // Remove the virtual camera in the requesting account, as it is CurrentUser.
        string helper=PathFor("SystemCamera.exe");
        bool registered=File.Exists(helper)&&Run(helper,"listed",false)==0;
        if(registered&&Run(helper,"remove",false)!=0)return 11;
        try{
            int rc=Run(Assembly.GetExecutingAssembly().Location,"remove-files",true);
            if(rc==0||rc==3010)AirLens.UiLanguage.Clear();
            if(rc!=0&&rc!=3010&&registered&&File.Exists(helper))Run(helper,"start",false);
            return rc;
        }catch(System.ComponentModel.Win32Exception){
            if(registered&&File.Exists(helper))Run(helper,"start",false);
            throw;
        }
    }
    static int Execute(string[] args){
        if(Directory.Exists(folder)&&(File.GetAttributes(folder)&FileAttributes.ReparsePoint)!=0)return 4;
        Check(mf,"AirLensMF.dll");Check(ds,"AirLensDS.dll");
        if(args.Length==0){
#if UNINSTALLER
            if(MessageBox.Show(L10n("卸载 AirLens 无线摄像头、控制中心并清除本机绑定？\n请先关闭正在使用摄像头的应用。","Uninstall AirLens, Control Center and the local pairing?\nClose apps using the camera first."),L10n("卸载 AirLens","Uninstall AirLens"),MessageBoxButtons.OKCancel,MessageBoxIcon.Question)!=DialogResult.OK)return 1;
            args=new[]{"remove"};
#else
            if(MessageBox.Show(L10n("安装 AirLens 1.0.1 无线摄像头和控制中心？首次使用时，请在手机上确认。","Install AirLens 1.0.1 and Control Center? Approve the first connection on your phone."),"AirLens",MessageBoxButtons.OKCancel)!=DialogResult.OK)return 1;
            args=new[]{"install"};
#endif
        }
        if(args.Length!=1)return 7;
        if(args[0]=="remove")return Uninstall();
        if(args[0]=="remove-files"){
            if(!new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator))return 5;
            return Remove();
        }
#if !UNINSTALLER
        if(args[0]=="migrate-paperlens"){CleanPaperLens();Install();return 0;}
        if(args[0]=="update-center"){Install(true);return 0;}
        if(args[0]=="update-files"){Install();return 0;}
        if(args[0]=="install"){
            int rc=Run(Assembly.GetExecutingAssembly().Location,"machine",true);
            if(rc!=0)return rc;
            if(Run(PathFor("SystemCamera.exe"),"listed",false)!=0)
                return Run(PathFor("SystemCamera.exe"),"start",false)==0?0:12;
            return 0;
        }
        if(args[0]=="machine"){Install();return 0;}
#endif
        return 7;
    }
    [STAThread] static int Main(string[] args){
        try{
            int code=Execute(args);
            if(args.Length==0&&code!=1){
#if UNINSTALLER
                MessageBox.Show(code==0?L10n("AirLens 已卸载。","AirLens has been uninstalled."):code==3010?L10n("AirLens 已卸载。Windows 将在下次重启时清理被占用的文件。","AirLens has been uninstalled. Windows will remove locked files on the next restart."):L10n("卸载未完成，错误码 ","Uninstall incomplete. Error ")+code,"AirLens");
#else
                MessageBox.Show(code==0?L10n("已安装。打开手机 AirLens，在电脑应用中选择 AirLens 摄像头，首次连接请在手机上点「允许并记住」。","AirLens is installed. Open the phone app and choose AirLens on your PC. Tap Allow and remember on your phone."):L10n("安装未完成，错误码 ","Installation incomplete. Error ")+code,"AirLens");
#endif
            }
            return code;
        }catch(Exception ex){
            Console.Error.WriteLine(ex.ToString());
            if(args.Length==0)MessageBox.Show(ex.Message,"AirLens");
            return 10;
        }
    }
}
