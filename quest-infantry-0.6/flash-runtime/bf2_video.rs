//! The original Video page edits a draft and explicitly applies or cancels it.
use super::*;
use std::sync::Mutex;

const KEYS:[&str;9]=["TerrainQuality","EffectsQuality","GeometryQuality","TextureQuality","LightingQuality","DynamicShadowsQuality","DynamicLightingQuality","Antialiasing","TextureFilteringQuality"];
const DEFAULT:[u8;9]=[3,3,3,3,2,3,3,0,3];
#[derive(Clone,PartialEq)]
struct Options { values:[u8;9], distance:f64, scheme:u8 }
impl Default for Options {
    fn default()->Self{Self{values:DEFAULT,distance:1.,scheme:3}}
}
fn valid(index:usize,n:u8)->bool{
    match index{5|6=>n<=3,7=>matches!(n,0|2|4),_=>matches!(n,1..=3)}
}
fn number(text:&str)->Option<u8>{
    if text.eq_ignore_ascii_case("Off"){return Some(0);}
    text.trim_end_matches("Samples").trim_end_matches('x').parse().ok()
}
impl Options {
    fn load(path:&std::path::Path)->Self{
        let mut s=Self::default();
        for line in std::fs::read_to_string(path).unwrap_or_default().lines(){
            let mut words=line.split_whitespace();
            let (Some(key),Some(value))=(words.next().and_then(|w|w.strip_prefix("VideoSettings.set")),words.next())else{continue};
            if let Some(i)=KEYS.iter().position(|k|*k==key){
                if let Some(v)=number(value).filter(|v|valid(i,*v)){s.values[i]=v;}
            }else if key=="ViewDistanceScale"{
                if let Ok(v)=value.parse::<f64>(){if v.is_finite(){s.distance=v.clamp(0.5,1.);}}
            }else if key=="VideoOptionScheme"{if let Ok(n @ 0..=3)=value.parse::<u8>(){s.scheme=n;}}
        }
        s
    }
    fn save(&self,path:&std::path::Path)->std::io::Result<()>{
        let mut text=String::new();
        for line in std::fs::read_to_string(path).unwrap_or_default().lines(){
            let key=line.split_whitespace().next().unwrap_or("").strip_prefix("VideoSettings.set").unwrap_or("");
            if !KEYS.contains(&key)&&key!="VideoOptionScheme"&&key!="ViewDistanceScale"{text.push_str(line);text.push('\n');}
        }
        for(i,k)in KEYS.iter().enumerate(){
            let n=self.values[i];let value=if i==7{if n==0{"Off".into()}else{format!("{n}Samples")}}else{n.to_string()};
            text.push_str(&format!("VideoSettings.set{k} {value}\n"));
        }
        text.push_str(&format!("VideoSettings.setViewDistanceScale {}\nVideoSettings.setVideoOptionScheme {}\n",self.distance,self.scheme));
        let temp=path.with_extension("con.tmp");std::fs::write(&temp,text)?;std::fs::rename(temp,path)
    }
    fn publish(&self){
        let mut cmd=String::from("video");for value in self.values{cmd.push_str(&format!(" {value}"));}cmd.push_str(&format!(" {}",self.distance));
        let mut q=commands().lock().unwrap();q.retain(|s|!s.starts_with("video "));q.push(cmd);
    }
}
struct Video { path:PathBuf, applied:Options, draft:Options }
fn state()->std::sync::MutexGuard<'static,Video>{
    static DATA:OnceLock<Mutex<Video>>=OnceLock::new();
    let path=docs_dir().join("Profiles").join(&profile().id).join("Video.con");
    let mut s=DATA.get_or_init(||Mutex::new(Video{path:PathBuf::new(),applied:Options::default(),draft:Options::default()})).lock().unwrap();
    if s.path!=path{let v=Options::load(&path);v.publish();*s=Video{path,applied:v.clone(),draft:v};}
    s
}
fn display()->String{std::env::var("BF2_QUEST_DISPLAY").unwrap_or_else(|_|"OpenXR headset".into())}
fn label(kind:usize,n:u8)->String{
    if kind==0{return display();}
    let word=match kind{
        9=>["Low","Medium","High","Custom"].get(n as usize).unwrap_or(&"Custom").to_string(),
        10 if n!=0=>format!("{n}Samples"),
        _=>["Off","Low","Medium","High"].get(n as usize).unwrap_or(&"Off").to_string()
    };
    lexicon().get(&format!("VIDEOSETTINGS_{word}")).cloned().unwrap_or(word)
}
fn string<'gc>(a:&mut Activation<'_,'gc>,s:&str)->Value<'gc>{AvmString::new_utf8(a.gc(),s).into()}
pub(super) fn rows<'gc>(a:&mut Activation<'_,'gc>,query:&str)->Result<Value<'gc>,Error<'gc>>{
    let kind=query.split_whitespace().nth(1).and_then(|s|s.parse().ok()).unwrap_or(99);
    let entries:&[u8]=match kind{0=>&[0],2..=6|11=>&[1,2,3],7..=9=>&[0,1,2,3],10=>&[0,2,4],_=>&[]};
    let proto=a.prototypes().object;let id=AvmString::new_utf8(a.gc(),"id");
    let list=Object::new(a.strings(),Some(proto));list.set(id,string(a,query),a)?;
    let header=crate::avm1::ArrayBuilder::new(a).with([Value::from(list)]);
    let count=AvmString::new_utf8(a.gc(),"totalCount");header.set(count,Value::from(entries.len()as f64),a)?;
    let mut rows=vec![Value::from(header)];
    for &n in entries{
        let meta=Object::new(a.strings(),Some(proto));meta.set(id,string(a,&n.to_string()),a)?;
        let disabled=AvmString::new_utf8(a.gc(),"disabled");meta.set(disabled,false,a)?;
        let values=[Value::from(meta),string(a,&label(kind,n))];rows.push(crate::avm1::ArrayBuilder::new(a).with(values).into());
    }
    Ok(crate::avm1::ArrayBuilder::new(a).with(rows).into())
}
macro_rules! quality {
    ($getter:ident,$setter:ident,$slot:expr,$kind:expr)=>{
        fn $getter<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
            let v=state().draft.values[$slot];Ok(string(a,&label($kind,v)))
        }
        fn $setter<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,v:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
            if let Some(value)=v.first(){let n=value.coerce_to_string(a)?.to_string();if let Some(x)=number(&n).filter(|n|valid($slot,*n)){
                let mut s=state();if s.draft.values[$slot]!=x{s.draft.values[$slot]=x;s.draft.scheme=3;}
            }}Ok(Value::Undefined)
        }
    };
}
quality!(get_terrain,set_terrain,0,2);quality!(get_effects,set_effects,1,3);quality!(get_geometry,set_geometry,2,4);
quality!(get_texture,set_texture,3,5);quality!(get_light,set_light,4,6);quality!(get_shadows,set_shadows,5,7);
quality!(get_dynamic,set_dynamic,6,8);quality!(get_aa,set_aa,7,10);quality!(get_filter,set_filter,8,11);
fn scheme<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    Ok(string(a,&label(9,state().draft.scheme)))
}
fn set_scheme<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    if let Some(value)=args.first(){let value=value.coerce_to_f64(a)?;
        if value.is_finite()&&(0.0..=3.).contains(&value){let n=value as u8;let mut s=state();
            if n<3{let q=n+1;s.draft.values=[q,q,q,q,q,if q==1{0}else{q},q,0,q];s.draft.distance=if q==1{0.75}else{1.};}
            s.draft.scheme=n;
        }
    }Ok(Value::Undefined)
}
fn distance<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(state().draft.distance.into())}
fn set_distance<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    if let Some(v)=args.first(){let n=v.coerce_to_f64(a)?;if n.is_finite(){let mut s=state();let n=n.clamp(0.5,1.);if (n-s.draft.distance).abs()>0.00001{s.draft.distance=n;s.draft.scheme=3;}}}Ok(Value::Undefined)
}
fn resolution<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,&display()))}
fn reset<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{state().draft=Options::default();Ok(true.into())}
fn cancel<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{let mut s=state();s.draft=s.applied.clone();Ok(true.into())}
fn boot<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{state().applied.publish();Ok(false.into())}
fn no<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(false.into())}
fn apply<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let mut s=state();if session::game_running(){return Ok(true.into());}
    if s.applied==s.draft{return Ok(false.into());}
    if let Err(err)=s.draft.save(&s.path){tracing::error!(target:"bf2_bridge","Saving Video.con: {err}");return Ok(false.into());}
    s.applied=s.draft.clone();s.applied.publish();Ok(true.into())
}
pub(super) fn methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
    ("getSelectedTerrainQuality",get_terrain),("setTerrainQuality",set_terrain),("getSelectedEffectsQuality",get_effects),("setEffectsQuality",set_effects),
    ("getSelectedGeometryQuality",get_geometry),("setGeometryQuality",set_geometry),("getSelectedTexturequality",get_texture),("setTextureQuality",set_texture),
    ("getSelectedLightingQuality",get_light),("setLightingQuality",set_light),("getSelectedDynamicShadowsQuality",get_shadows),("setDynamicShadowsQuality",set_shadows),
    ("getSelectedDynamicLightingQuality",get_dynamic),("setDynamicLightingQuality",set_dynamic),("getSelectedAntialias",get_aa),("setAntialiasing",set_aa),
    ("getSelectedTextureFiltering",get_filter),("setTextureFilteringQuality",set_filter),("getViewDistanceScale",distance),("setViewDistanceScale",set_distance),
    ("getSelectedVideoOptionScheme",scheme),("setVideoOptionScheme",set_scheme),("getSelectedResolution",resolution),("setResolution",no),
    ("getLCDDisplayModes",no),("setLCDDisplayModes",no),("needsReboot",no),("isRunningWithUnsupportedDrivers",boot),("reset",reset),("cancel",cancel),("apply",apply)
]}
