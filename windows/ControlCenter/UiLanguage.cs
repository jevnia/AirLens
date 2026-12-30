using System;
using System.Globalization;
using Microsoft.Win32;

namespace AirLens {
    internal static class UiLanguage {
        const string Key=@"Software\AirLens";
        internal static int Mode=Read();
        internal static bool Chinese {
            get {return Mode==2||(Mode==0&&CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="zh");}
        }
        static int Read(){
            try{
                string value=Registry.GetValue(@"HKEY_CURRENT_USER\"+Key,"Language","") as string ?? "";
                return value=="zh-CN"?2:value=="en"?1:0;
            }catch(Exception){return 0;}
        }
        internal static void Choose(int mode){
            Mode=mode;
            try{
                using(var key=Registry.CurrentUser.CreateSubKey(Key))
                    key.SetValue("Language",mode==2?"zh-CN":mode==1?"en":"system");
            }catch(UnauthorizedAccessException){}
        }
        internal static void Clear(){
            using(var key=Registry.CurrentUser.OpenSubKey(Key,true)){
                if(key==null)return;
                key.DeleteValue("Language",false);
                if(key.ValueCount!=0||key.SubKeyCount!=0)return;
            }
            Registry.CurrentUser.DeleteSubKey(Key,false);
        }
    }
}
