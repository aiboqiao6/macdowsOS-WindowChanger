using System;
class TestReady {
    static int count;
    static void Check(int width,int strip,long age,long elapsed,bool expected) {
        if (TitleLaunch.WaitForTitle(width,strip,age,elapsed)!=expected)
            throw new Exception("unexpected readiness at "+width+" "+strip+" "+age+" "+elapsed);
        ++count;
    }
    static void Main() {
        Check(1800,1800,0,2100,true);
        Check(1800,282,2000,4100,false);
        Check(480,282,0,1300,false);
        Check(0,0,0,0,false);
        Check(100,0,0,0,false);
        Check(1200,1200,3199,8399,true);
        Check(1200,1200,3200,8399,false);
        Check(1200,1200,3199,8400,false);
        Check(1200,1200,-1,3200,false);
        Check(1200,1200,0,-1,false);
        Console.WriteLine("PASS "+count+" title readiness checks");
    }
}
