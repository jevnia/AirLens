# Test real verifier code with temporary P-256 keys, an in-memory approval store and a fake clock.
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$dir='build/authority-test'
New-Item -ItemType Directory -Force $dir|Out-Null
$src=Get-Content android/Authority.java -Raw
function Excerpt([string]$from,[string]$to){
    $first=$src.IndexOf($from)
    $last=$src.IndexOf($to,$first)
    if($first -lt 0 -or $last -lt $first){throw "Authority.java changed near $from"}
    return $src.Substring($first,$last-$first)
}
$body=@"
import java.io.*;
import java.math.*;
import java.net.*;
import java.security.*;
import java.security.spec.*;
import java.util.*;
import static java.nio.charset.StandardCharsets.*;
class Authority {
    static class SystemClock {static long t=10000;static long elapsedRealtime(){return t;}}
    static class Server {static void close(Socket s){try{if(s!=null)s.close();}catch(Exception e){throw new AssertionError();}}}
    static class Records extends HashSet<String> {
        Records edit(){return this;}
        Records remove(String k){super.remove(k);return this;}
        boolean commit(){return true;}
        String getString(String k,String fallback){return fallback;}
        Records putString(String k,String value){add(k);return this;}
    }
    Records records=new Records(),blocked=new Records();
    final String fingerprint="local-test-only";
    Socket listener;
    int prompts;
    private boolean approve(String pub,String name,String ip){
        prompts++;
        expect("PC".equals(name));return false;
    }
    $(Excerpt '    private final SecureRandom' '    private final String fingerprint')
    $(Excerpt '    static String hex' '    private boolean approve')
    $(Excerpt '    synchronized boolean valid' '    void manage()')
    static void expect(boolean ok){if(!ok)throw new AssertionError();}
    static String prove(Authority a,KeyPair pair,String nonce,String path)throws Exception{
        Signature signer=Signature.getInstance("SHA256withECDSAinP1363Format");
        signer.initSign(pair.getPrivate());
        signer.update(("AirLens3\n"+a.fingerprint+"\n"+nonce+"\n"+path).getBytes(US_ASCII));
        return pub(pair)+" "+nonce+" "+hex(signer.sign());
    }
    static String pub(KeyPair pair){
        byte[] b=pair.getPublic().getEncoded();return hex(Arrays.copyOfRange(b,b.length-64,b.length));
    }
    public static void main(String[] args)throws Exception{
        KeyPairGenerator g=KeyPairGenerator.getInstance("EC");g.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair pc=g.generateKeyPair(),other=g.generateKeyPair();
        Authority a=new Authority();String ip="192.168.1.20",next="192.168.1.21",beat="/heartbeat";
        String join="/join/5043";
        expect(a.verify(ip,beat,prove(a,pc,a.issue(ip),beat))==null&&a.prompts==0);
        expect(a.verify(ip,join,prove(a,other,a.issue(ip),beat))==null&&a.prompts==0);
        expect(a.verify(ip,join,prove(a,pc,a.issue(ip),join))==null&&a.prompts==1);
        expect(a.verify(ip,"/live/1080/1440/30",prove(a,pc,a.issue(ip),"/live/1080/1440/30"))==null);
        a.records.add(pub(pc));
        expect(a.verify(ip,join,prove(a,pc,a.issue(ip),join))!=null&&a.prompts==1);
        String h=prove(a,pc,a.issue(ip),beat);
        expect(a.verify(next,beat,h)==null);
        String key=a.verify(ip,beat,h);
        expect(key!=null&&a.verify(ip,beat,h)==null);
        expect(a.verify(ip,beat,prove(a,pc,a.issue(ip),"/status"))==null);
        expect(a.verify(ip,beat,prove(a,other,a.issue(ip),beat))==null);
        Socket s=new Socket();expect(a.attach(key,s));
        SystemClock.t+=59000;a.expire();expect(!s.isClosed());
        SystemClock.t+=1000;a.expire();expect(s.isClosed()&&a.valid(key));
        key=a.verify(next,beat,prove(a,pc,a.issue(next),beat));
        s=new Socket();expect(key!=null&&a.attach(key,s));a.revoke(pub(pc));
        expect(s.isClosed()&&!a.valid(key)&&"revoked".equals(a.verify(next,beat,prove(a,pc,a.issue(next),beat))));
        expect("revoked".equals(a.verify(ip,join,prove(a,pc,a.issue(ip),join)))&&a.prompts==1);
        a.close();expect(a.issue(ip).isEmpty());
        System.out.println("PASS first join, denied video, silent return, suppressed revoked prompt, one-time challenge, path, address, unrelated key, expiry, new IP, revocation and close");
    }
}
"@
Set-Content "$dir/Authority.java" $body -Encoding utf8
javac -encoding UTF-8 -d $dir "$dir/Authority.java"
if($LASTEXITCODE){throw 'Verifier test compile failed'}
java -cp $dir Authority
if($LASTEXITCODE){throw 'Verifier test failed'}
