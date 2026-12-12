using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;
namespace BF2VR {
 public sealed class AudioRecipe {
  public int id,start,count,fade,filter,rate,phase;
  public string weapon,entry,archive,mod,sha256;
  public double gain;
  public bool gainFirst,truncate;
 }
 public static class ReloadAudioBuilder {
  public static double[] Decode(byte[] raw,AudioRecipe recipe){
   using(var stream=new MemoryStream(raw)) using(var r=new BinaryReader(stream)){
    if(new string(r.ReadChars(4))!="RIFF")throw new InvalidDataException("Invalid WAV.");r.ReadUInt32();if(new string(r.ReadChars(4))!="WAVE")throw new InvalidDataException("Invalid WAV.");
    int channels=0,rate=0,bits=0,format=0;byte[] pcm=null;
    while(stream.Position+8<=stream.Length){string type=new string(r.ReadChars(4));int size=checked((int)r.ReadUInt32());long next=stream.Position+size+(size&1);if(size<0||next>stream.Length+1)throw new InvalidDataException("Truncated WAV.");
     if(type=="fmt "){if(size<16)throw new InvalidDataException("Invalid WAV format.");format=r.ReadUInt16();channels=r.ReadUInt16();rate=r.ReadInt32();r.ReadUInt32();r.ReadUInt16();bits=r.ReadUInt16();}
     else if(type=="data"){if(size>20000000)throw new InvalidDataException("Audio too large.");pcm=r.ReadBytes(size);}
     stream.Position=Math.Min(next,stream.Length);
    }
    if(format!=1||bits!=16||channels<1||channels>8||rate<8000||rate>96000||pcm==null||pcm.Length%(channels*2)!=0)throw new InvalidDataException("Expected original PCM16 audio.");
    var x=new double[pcm.Length/(channels*2)];for(int i=0;i<x.Length;i++){for(int c=0;c<channels;c++)x[i]+=BitConverter.ToInt16(pcm,(i*channels+c)*2);x[i]/=channels;}
    if(recipe.filter==2){if(rate!=44100||recipe.rate!=22050)throw new InvalidDataException("Unexpected pin audio.");var pair=new double[(x.Length-recipe.phase)/2];for(int i=0;i<pair.Length;i++)pair[i]=(x[2*i+recipe.phase]+x[2*i+recipe.phase+1])/2;return pair;}
    if(rate==recipe.rate)return x;
    int taps=recipe.filter,half=taps/2;if(taps!=63&&taps!=95)throw new InvalidDataException("Unknown audio filter.");double cutoff=.9*recipe.rate/rate,sum=0;var k=new double[taps];
    for(int j=0;j<taps;j++){int t=j-half;double sinc=t==0?1:Math.Sin(Math.PI*cutoff*t)/(Math.PI*cutoff*t);k[j]=cutoff*sinc*(.54-.46*Math.Cos(2*Math.PI*j/(taps-1)));sum+=k[j];}for(int j=0;j<taps;j++)k[j]/=sum;
    var f=new double[x.Length];for(int i=0;i<x.Length;i++)for(int j=0;j<taps;j++){int p=i+half-j;if(p>=0&&p<x.Length)f[i]+=x[p]*k[j];}
    int count=taps==63&&rate==44100?(x.Length+1)/2:(int)((long)x.Length*recipe.rate/rate);var y=new double[count];
    for(int i=0;i<count;i++){double p=(double)i*rate/recipe.rate;int lo=(int)p,hi=Math.Min(lo+1,f.Length-1);y[i]=f[lo]+(f[hi]-f[lo])*(p-lo);}return y;
   }
  }
  public static byte[] Cut(double[] x,AudioRecipe a){
   if(a.entry=="")return new byte[2];
   if(a.count<1||a.count>22050||a.start<0||a.start>x.Length-a.count)throw new InvalidDataException("Reload sound differs from supported source: "+a.weapon);
   var b=new byte[a.count*2];int fade=Math.Min(a.fade,a.count/2);
   for(int i=0;i<a.count;i++){double v=x[a.start+i];if(a.gainFirst)v*=a.gain;
    if(fade>1){if(i<fade)v*=i*(1.0/(fade-1));if(i>=a.count-fade)v*=1-(i-(a.count-fade))*(1.0/(fade-1));}
    if(!a.gainFirst)v*=a.gain;
    short n=(short)Math.Max(-32768,Math.Min(32767,a.truncate?Math.Truncate(v):Math.Round(v,MidpointRounding.ToEven)));b[i*2]=(byte)n;b[i*2+1]=(byte)(n>>8);
   }return b;
  }
 }
 public static class CueTool {
  public static void Main(string[] args) {
   if(args.Length!=3) throw new ArgumentException("Expected game root, recipes JSON and output directory.");
   var recipes=new JavaScriptSerializer().Deserialize<AudioRecipe[]>(File.ReadAllText(args[1]));
   Directory.CreateDirectory(args[2]);
   foreach (var a in recipes) {
    byte[] cue=new byte[2];
    string file=Path.Combine(args[0],a.archive);
    if (!String.IsNullOrEmpty(a.entry) && (File.Exists(file) || !String.Equals(a.mod,"DZB2",StringComparison.OrdinalIgnoreCase))) {
     using(var zip=ZipFile.OpenRead(file)) {
      var entry=zip.Entries.First(e=>String.Equals(e.FullName,a.entry,StringComparison.OrdinalIgnoreCase));
      using(var raw=new MemoryStream()) {
       using(var stream=entry.Open()) stream.CopyTo(raw);
       cue=ReloadAudioBuilder.Cut(ReloadAudioBuilder.Decode(raw.ToArray(),a),a);
      }
     }
     using(var sha=System.Security.Cryptography.SHA256.Create()) {
      var digest=BitConverter.ToString(sha.ComputeHash(cue)).Replace("-","").ToLowerInvariant();
      if(digest!=a.sha256) throw new InvalidDataException("Unexpected audio content for "+a.weapon);
     }
    }
    File.WriteAllBytes(Path.Combine(args[2],a.weapon+".pcm"),cue);
   }
   Console.WriteLine("Prepared "+recipes.Length+" local reload cues.");
  }
 }
}
