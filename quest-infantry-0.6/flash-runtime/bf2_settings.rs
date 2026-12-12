//! General-options bridge for the original BF2 movie. The movie uses unit
//! transparency; native General.con stores opacity bytes. Keep that distinction
//! at the boundary and preserve unrelated profile lines when saving.
use super::*;
use std::sync::Mutex;

#[derive(Clone,Copy,PartialEq)]
struct Volumes { music:f64, effects:f64 }

impl Volumes {
    fn stock()->Self { Self{music:0.5,effects:1.0} }
    fn overlay(mut self, text:&str)->Self {
        for line in text.lines(){
            let mut fields=line.split_whitespace();
            let Some(key)=fields.next() else {continue;};
            let Some(n)=fields.next().and_then(|s|s.parse::<f64>().ok()).filter(|v|(0.0..=1.0).contains(v)) else {continue;};
            match key {
                "AudioSettings.setMusicVolume"=>self.music=n,
                "AudioSettings.setEffectsVolume"=>self.effects=n,
                _=>{}
            }
        }
        self
    }
    fn profile(self,path:&std::path::Path)->Self{
        std::fs::read_to_string(path).map_or(self,|text|self.overlay(&text))
    }
}
struct AudioSetting { file:PathBuf, saved:Volumes, draft:Volumes }

fn audio_setting()->std::sync::MutexGuard<'static,AudioSetting>{
    static DATA:OnceLock<Mutex<AudioSetting>>=OnceLock::new();
    let file=docs_dir().join("Profiles").join(&profile().id).join("Audio.con");
    let mut s=DATA.get_or_init(||Mutex::new(AudioSetting{file:PathBuf::new(),saved:Volumes::stock(),draft:Volumes::stock()})).lock().unwrap();
    if s.file!=file{
        let saved=Volumes::stock().overlay(&std::env::var("BF2_AUDIO_DEFAULTS").unwrap_or_default()).profile(&file);
        *s=AudioSetting{file,saved,draft:saved};
    }
    s
}
pub(super) fn publish_volumes(){
    let v=audio_setting().draft;
    let mut queue=commands().lock().unwrap();
    queue.retain(|cmd|!cmd.starts_with("music_volume ") && !cmd.starts_with("effects_volume "));
    queue.push(format!("music_volume {}",v.music));
    queue.push(format!("effects_volume {}",v.effects));
}
fn music_get<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    Ok(audio_setting().draft.music.into())
}
fn effects_get<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    Ok(audio_setting().draft.effects.into())
}
fn slider_value<'gc>(a:&mut Activation<'_,'gc>,args:&[Value<'gc>])->Result<Option<f64>,Error<'gc>>{
    let Some(value)=args.first() else{return Ok(None);};
    let n=value.coerce_to_f64(a)?;
    Ok(n.is_finite().then(||n.clamp(0.,1.)))
}
fn music_set<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    if let Some(n)=slider_value(a,args)?{audio_setting().draft.music=n;}
    Ok(Value::Undefined)
}
fn effects_set<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    if let Some(n)=slider_value(a,args)?{audio_setting().draft.effects=n;}
    Ok(Value::Undefined)
}
fn volume_preview<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    publish_volumes();Ok(true.into())
}
fn get_eax<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    // The Audio page refreshes its EAX checkbox with setValue(getEnableEAX()).
    // That widget dispatches its change callback even on a refresh. Use its
    // one-shot suppression so the callback cannot recursively refresh the page.
    // An actual input event still reaches the movie's normal change handler.
    if let Some(panel)=a.this_cell().as_object(a){
        let key=AvmString::new_utf8(a.gc(),"eax");
        if let Some(widget)=panel.get(key,a)?.as_object(a){
            let callback=AvmString::new_utf8(a.gc(),"callBackFunction");
            // dice.UI stores the callback name in a boxed ActionScript String.
            if widget.get(callback,a)?.coerce_to_string(a)?.to_string()=="setEax"{
                let cancel=AvmString::new_utf8(a.gc(),"m_nextCallbackIsCancelled");
                widget.set(cancel,true,a)?;
            }
        }
    }
    // The Quest AAudio backend has no EAX processor.
    Ok(false.into())
}
fn audio_cancel<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    {let mut s=audio_setting();s.draft=s.saved;}
    publish_volumes();Ok(true.into())
}
fn audio_reset<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    audio_setting().draft=Volumes::stock().overlay(&std::env::var("BF2_AUDIO_RESET").unwrap_or_default())
        .profile(&docs_dir().join("Profiles/Default/Audio.con"));
    publish_volumes();Ok(true.into())
}
fn audio_save<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let mut s=audio_setting();
    if s.saved!=s.draft{
        let old=match std::fs::read_to_string(&s.file){
            Ok(text)=>text,
            Err(error) if error.kind()==std::io::ErrorKind::NotFound=>String::new(),
            Err(error)=>{tracing::error!(target:"bf2_bridge","Unable to read Audio.con: {error}");return Ok(false.into());}
        };
        let mut text=String::new();
        let changed=[("AudioSettings.setMusicVolume",s.saved.music,s.draft.music),
                     ("AudioSettings.setEffectsVolume",s.saved.effects,s.draft.effects)];
        for line in old.lines(){
            if !changed.iter().any(|(key,before,after)|before!=after && line.split_whitespace().next()==Some(*key)){
                text.push_str(line);text.push('\n');
            }
        }
        for (key,before,after) in changed{if before!=after{text.push_str(&format!("{key} {after}\n"));}}
        let temp=s.file.with_extension("con.tmp");
        if let Err(error)=std::fs::write(&temp,text).and_then(|_|std::fs::rename(&temp,&s.file)){
            tracing::error!(target:"bf2_bridge","Unable to save Audio.con: {error}");return Ok(false.into());
        }
        s.saved=s.draft;
    }
    drop(s);publish_volumes();Ok(true.into())
}
pub(super) fn audio_methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
    ("getMusicVolume",music_get),("setMusicVolume",music_set),("getEffectsVolume",effects_get),("setEffectsVolume",effects_set),("applyVolume",volume_preview),
    ("cancel",audio_cancel),("apply",audio_save),("reset",audio_reset),("getEnableEAX",get_eax),
]}

struct Field {name:&'static str,initial:f64,min:f64,max:f64,boolean:bool,opacity:bool}
const FIELDS:&[Field]=&[
    Field{name:"HUDTransparency",initial:0.2,min:0.,max:1.,boolean:false,opacity:true},
    Field{name:"MinimapTransparency",initial:0.2,min:0.,max:1.,boolean:false,opacity:true},
    Field{name:"MapIconAlphaTransparency",initial:0.,min:0.,max:1.,boolean:false,opacity:true},
    Field{name:"MinimapRotate",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"AutoReady",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"AutoReload",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"OutOfVoting",initial:0.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"ConfirmQuit",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"ItemSelectionReverseItems",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
    Field{name:"ConnectionType",initial:4.,min:4.,max:5.,boolean:false,opacity:false},
    Field{name:"BotSkill",initial:0.,min:0.,max:1.,boolean:false,opacity:false},
    Field{name:"MaxBots",initial:15.,min:0.,max:255.,boolean:false,opacity:false},
    Field{name:"MaxBotsIncludeHumans",initial:1.,min:0.,max:1.,boolean:true,opacity:false},
];
struct Settings {profile_id:String,values:Vec<f64>,rgba:[u8;4],dirty:bool}
fn path()->PathBuf {docs_dir().join("Profiles").join(&profile().id).join("General.con")}
fn load_settings(profile_id:String)->Settings{
    let mut result=Settings{profile_id,values:FIELDS.iter().map(|f|f.initial).collect(),rgba:[255,255,0,204],dirty:false};
    if let Ok(text)=std::fs::read_to_string(path()){
        for line in text.lines(){
            let mut words=line.split_whitespace();let Some(key)=words.next().and_then(|s|s.strip_prefix("GeneralSettings.set"))else{continue;};
            if key=="CrosshairColor"{
                let values:Vec<_>=words.filter_map(|s|s.parse::<u8>().ok()).collect();
                if values.len()==4{result.rgba.copy_from_slice(&values);}continue;
            }
            if let Some((i,f))=FIELDS.iter().enumerate().find(|(_,f)|f.name==key){
                if let Some(n)=words.next().and_then(|s|s.parse::<f64>().ok()).filter(|v|v.is_finite()){
                    result.values[i]=(if f.opacity{1.-n/255.}else{n}).clamp(f.min,f.max);
                }
            }
        }
    }
    result
}
fn state()->std::sync::MutexGuard<'static,Settings>{
    static ONCE:OnceLock<Mutex<Settings>>=OnceLock::new();
    let current_id=profile().id.clone();
    let mut guard=ONCE.get_or_init(||Mutex::new(load_settings(current_id.clone()))).lock().unwrap();
    if guard.profile_id!=current_id{
        *guard=load_settings(current_id);
    }
    guard
}
fn get<'gc>(name:&str)->Value<'gc>{
    let i=FIELDS.iter().position(|f|f.name==name).unwrap();let value=state().values[i];
    if FIELDS[i].boolean{Value::from(value!=0.)}else{Value::from(value)}
}
fn set<'gc>(name:&str,activation:&mut Activation<'_,'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let i=FIELDS.iter().position(|f|f.name==name).unwrap();let f=&FIELDS[i];
    let Some(value)=args.first()else{return Ok(Value::Undefined);};
    let n=if f.boolean{if value.as_bool(activation.swf_version()){1.}else{0.}}else{value.coerce_to_f64(activation)?};
    if n.is_finite(){let n=n.clamp(f.min,f.max);let mut s=state();if s.values[i]!=n{s.values[i]=n;s.dirty=true;}}
    Ok(Value::Undefined)
}
macro_rules! field {
    ($get:ident,$set:ident,$name:literal)=>{
        fn $get<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(get($name))}
        fn $set<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,v:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{set($name,a,v)}
    }
}
field!(get_hud,set_hud,"HUDTransparency");field!(get_minimap,set_minimap,"MinimapTransparency");
field!(get_icons,set_icons,"MapIconAlphaTransparency");field!(get_rotate,set_rotate,"MinimapRotate");
field!(get_ready,set_ready,"AutoReady");field!(get_reload,set_reload,"AutoReload");
field!(get_vote,set_vote,"OutOfVoting");field!(get_quit,set_quit,"ConfirmQuit");
field!(get_reverse,set_reverse,"ItemSelectionReverseItems");field!(get_connection,set_connection,"ConnectionType");
field!(get_skill,set_skill,"BotSkill");field!(get_bots,set_bots,"MaxBots");field!(get_includes,set_includes,"MaxBotsIncludeHumans");
fn get_color<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let c=state().rgba;
    Ok(Value::from(((c[3]as u32)<<24|(c[0]as u32)<<16|(c[1]as u32)<<8|c[2]as u32)as f64))
}
fn set_color<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,v:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    if v.len()<3{return Ok(Value::Undefined);}
    let mut color=state().rgba;
    for(i,value)in v.iter().take(4).enumerate(){let n=value.coerce_to_f64(a)?;if !n.is_finite(){return Ok(Value::Undefined);}color[i]=n.round().clamp(0.,255.)as u8;}
    let mut s=state();if s.rgba!=color{s.rgba=color;s.dirty=true;}Ok(Value::Undefined)
}
fn apply<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let mut s=state();
    // Coalesce menu setup's many apply calls into one current host notification.
    let mut command=String::from("general");for v in &s.values{command.push_str(&format!(" {v}"));}for v in s.rgba{command.push_str(&format!(" {v}"));}
    let mut queue=commands().lock().unwrap();queue.retain(|c|!c.starts_with("general "));queue.push(command);drop(queue);
    if !s.dirty{return Ok(true.into());}
    let file=path();let old=std::fs::read_to_string(&file).unwrap_or_default();let mut text=String::new();
    for line in old.lines(){
        let key=line.split_whitespace().next().unwrap_or("").strip_prefix("GeneralSettings.set").unwrap_or("");
        if key!="CrosshairColor"&&!FIELDS.iter().any(|f|f.name==key){text.push_str(line);text.push('\n');}
    }
    for(f,v)in FIELDS.iter().zip(&s.values){let n=if f.opacity{((1.-v)*255.).round()}else{*v};text.push_str(&format!("GeneralSettings.set{} {}\n",f.name,n));}
    let c=s.rgba;text.push_str(&format!("GeneralSettings.setCrosshairColor {} {} {} {}\n",c[0],c[1],c[2],c[3]));
    let temp=file.with_extension("con.tmp");
    let saved=std::fs::write(&temp,text).and_then(|_|std::fs::rename(&temp,&file));
    if let Err(error)=saved{tracing::error!(target:"bf2_bridge","Unable to save General.con: {error}");return Ok(false.into());}
    s.dirty=false;Ok(true.into())
}
fn reset<'gc>(a:&mut Activation<'_,'gc>,o:Object<'gc>,v:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    {let mut s=state();s.values=FIELDS.iter().map(|f|f.initial).collect();s.rgba=[255,255,0,204];s.dirty=true;}apply(a,o,v)
}
pub(super) fn decimals<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let n=args.first().unwrap_or(&Value::Undefined).coerce_to_f64(a)?;
    let places=args.get(1).unwrap_or(&Value::Number(0.)).coerce_to_f64(a)?;
    let result=if n.is_finite(){format!("{:.*}",if places.is_finite(){places.clamp(0.,8.)as usize}else{0},n)}else{String::from("0")};
    Ok(AvmString::new_utf8(a.gc(),result).into())
}
pub(super) fn methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
    ("setUseBots",set_use_bots),("getUseBots",get_use_bots),
    ("getHUDTransparency",get_hud),("setHUDTransparency",set_hud),
    ("getMinimapTransparency",get_minimap),("setMinimapTransparency",set_minimap),
    ("getMapIconTransparency",get_icons),("setMapIconTransparency",set_icons),
    ("getMinimapRotate",get_rotate),("setMinimapRotate",set_rotate),
    ("getAutoReady",get_ready),("setAutoReady",set_ready),("getAutoReload",get_reload),("setAutoReload",set_reload),
    ("getOutOfVoting",get_vote),("setOutOfVoting",set_vote),("getConfirmQuit",get_quit),("setConfirmQuit",set_quit),
    ("getItemSelectionReverseItems",get_reverse),("setItemSelectionReverseItems",set_reverse),
    ("getConnectionType",get_connection),("setConnectionType",set_connection),
    ("getBotSkill",get_skill),("setBotSkill",set_skill),("getMaxBots",get_bots),("setMaxBots",set_bots),
    ("getMaxBotsIncludeHumans",get_includes),("setMaxBotsIncludeHumans",set_includes),
    ("getCrosshairColor",get_color),("setCrosshairColor",set_color),("apply",apply),("resetToDefault",reset),
]}
