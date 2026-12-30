using System;
using System.Runtime.InteropServices;
using System.Threading;

class ParamTest {
    [StructLayout(LayoutKind.Sequential)]
    struct Param { public int min,max,step,def,caps,value,flags; }
    [DllImport("AirLens-Engine.dll")] static extern int ParameterCall(int source,int prop,int value,int flags,out Param range);
    static Param Call(int source,int id,int v,int flags){
        Param p;
        int hr=ParameterCall(source,id,v,flags,out p);
        if(hr!=0)throw new Exception("hr="+hr.ToString("X8")+" id="+id);
        Console.WriteLine("{0} prop={1} range={2}..{3} caps={4} value={5} flags={6}",source,id,p.min,p.max,p.caps,p.value,p.flags);
        return p;
    }
    static int Main(string[] args){
        try{
            foreach(int kind in new[]{0,2}){
                foreach(int id in new[]{3,4,6}){
                    var old=Call(kind,id,0,0);
                    if(args.Length!=1||args[0]!="apply"||(old.caps&2)==0)continue;
                    int v=id==3?old.min+1:id==4?-7:500;
                    try{
                        Call(kind,id,v,2);Thread.Sleep(350);
                        var check=Call(2-kind,id,0,0);
                        if(check.value!=v||check.flags!=2)return 2;
                    }finally{
                        Call(kind,id,old.value,old.flags);Thread.Sleep(200);
                    }
                }
            }
            return 0;
        }catch(Exception e){Console.WriteLine(e.Message);return 1;}
    }
}
