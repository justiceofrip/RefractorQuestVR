//! State consumed by BF2 1.5's actual loading/briefing movie, endOfRound.swf.
//! The similarly named loadGame.swf is an unused development asset.
use super::*;
use std::sync::Mutex;
#[derive(Clone)]
struct Standing { id:u32, team:u32, points:i32, teamwork:i32, kills:i32, deaths:i32, name:String }
fn parse_standing(line:&str)->Option<Standing>{
    let f:Vec<_>=line.splitn(12,'\t').collect();
    if f.len()!=12{return None;}
    Some(Standing{id:f[0].parse().ok()?,team:f[1].parse().ok()?,points:f[2].parse().ok()?,
        teamwork:f[3].parse().ok()?,kills:f[4].parse().ok()?,deaths:f[5].parse().ok()?,name:f[11].into()})
}
#[derive(Default)]
struct Loading {path:String,mode:String,size:u32,progress:f64,ready:bool,stage:String,joined:bool,winner:i32,tickets:[i32;2],standings:Vec<Standing>}
fn state()->&'static Mutex<Loading>{static S:OnceLock<Mutex<Loading>>=OnceLock::new();S.get_or_init(||Mutex::new(Loading::default()))}
pub fn configure(path:&str,mode:&str,size:u32,progress:f64,ready:bool,stage:&str,winner:i32,tickets:[i32;2],standings:&str){
    let mut s=state().lock().unwrap();
    if s.path!=path || progress<s.progress || s.winner!=winner{s.joined=false;}
    s.path=path.to_lowercase();s.mode=mode.into();s.size=size;
    s.progress=if progress.is_finite(){progress.clamp(0.0,1.0)}else{0.0};
    s.winner=winner;s.tickets=tickets;
    s.standings=standings.lines().take(64).filter_map(parse_standing).collect();
    s.ready=ready && s.progress>=1.0;s.stage=stage.into();
}
fn string<'gc>(a:&mut Activation<'_,'gc>,s:&str)->Value<'gc>{AvmString::new_utf8(a.gc(),s).into()}
pub fn progress<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(state().lock().unwrap().progress.into())}
pub fn is_loading<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{let s=state().lock().unwrap();Ok((!s.path.is_empty()&&!s.ready).into())}
pub fn stage<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,&state().lock().unwrap().stage))}
pub fn yes<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(true.into())}
pub fn no<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(false.into())}
pub fn zero<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(0.into())}
pub fn one<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(1.into())}
pub fn ready<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let mut s=state().lock().unwrap();if s.ready&&!s.joined{s.joined=true;commands().lock().unwrap().push("join".into());}Ok(Value::Undefined)
}
fn path<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,&state().lock().unwrap().path))}
fn empty<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,""))}
fn name<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{let s=state().lock().unwrap();Ok(string(a,map_by_path(&s.path).map(|m|m.name.as_str()).unwrap_or(&s.path)))}
fn description<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{let s=state().lock().unwrap();let key=map_by_path(&s.path).map(|m|m.briefing.as_str()).unwrap_or("");Ok(string(a,lexicon().get(key).map(String::as_str).unwrap_or(key)))}
fn mode_description<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{let s=state().lock().unwrap();let key=map_by_path(&s.path).and_then(|m|m.modes.iter().find(|m|m.mode==s.mode&&m.size==s.size)).map(|m|m.locid.as_str()).unwrap_or("");Ok(string(a,lexicon().get(key).map(String::as_str).unwrap_or(key)))}
fn mode<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,&state().lock().unwrap().mode))}
fn mode_name<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,"Singleplayer"))}
fn size<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok((state().lock().unwrap().size as f64).into())}
fn has_map<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok((!state().lock().unwrap().path.is_empty()).into())}
pub fn first_load<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok((state().lock().unwrap().winner==0).into())}
fn is_over<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok((state().lock().unwrap().winner>0).into())}
fn previous_path<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let s=state().lock().unwrap();Ok(string(a,if s.winner>0{&s.path}else{""}))
}
fn winner<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    Ok((state().lock().unwrap().winner-1).into())
}
fn face_team<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let team=args.first().unwrap_or(&Value::Undefined).coerce_to_f64(a)?;
    let s=state().lock().unwrap();
    let idx=if team==0.{1}else{2};
    let mut army=if idx==1{"mec".to_string()}else{"us".to_string()};
    if !s.path.is_empty(){
        let init_path=std::path::PathBuf::from(&s.path).join("Init.con");
        if let Ok(text)=std::fs::read_to_string(init_path){
            let key=format!("gamelogic.setteamname {}",idx);
            for line in text.lines(){
                let lower=line.trim().to_ascii_lowercase();
                if lower.starts_with(&key){
                    if let Some(name)=line.split('"').nth(1){
                        army=name.to_ascii_lowercase();
                        break;
                    }
                }
            }
        }
    }
    Ok(string(a,&army))
}
fn tickets<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,args:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let team=args.first().unwrap_or(&Value::Undefined).coerce_to_f64(a)?;
    Ok(state().lock().unwrap().tickets[usize::from(team==1.)].into())
}
pub fn team_score<'gc>(a:&mut Activation<'_, 'gc>, query:&str) -> Result<Value<'gc>, Error<'gc>> {
    let mut args=query.split_whitespace().skip(1);
    let side=match args.next(){Some("0")=>1,Some("1")=>2,_=>0};
    let kind=args.next().unwrap_or("");
    let state=state().lock().unwrap();
    let mut team:Vec<_>=state.standings.iter().filter(|r| r.team==side).collect();
    team.sort_by_key(|r| (std::cmp::Reverse(r.points),std::cmp::Reverse(r.kills),r.deaths,r.id));
    let proto=a.prototypes().object;
    let list=Object::new(a.strings(),Some(proto));
    let id=AvmString::new_utf8(a.gc(),"id");
    list.set(id,string(a,query),a)?;
    let header=crate::avm1::ArrayBuilder::new(a).with([Value::from(list)]);
    let mut rows=vec![Value::from(header)];
    for (place, player) in team.into_iter().enumerate() {
        if kind!="0" && !(kind=="2" && player.id==0){continue;}
        let text=if player.id==0 {profile().name.clone()} else {player.name.clone()};
        let meta=Object::new(a.strings(),Some(proto));
        meta.set(id,Value::from(player.id as f64),a)?;
        let columns=[Value::from(meta),string(a,&(place+1).to_string()),string(a,&text),
            string(a,&player.points.to_string()),string(a,&player.teamwork.to_string()),
            string(a,&player.kills.to_string()),string(a,&player.deaths.to_string())];
        rows.push(Value::from(crate::avm1::ArrayBuilder::new(a).with(columns)));
    }
    let total=AvmString::new_utf8(a.gc(),"totalCount");
    header.set(total,Value::from((rows.len()-1) as f64),a)?;
    Ok(Value::from(crate::avm1::ArrayBuilder::new(a).with(rows)))
}

pub fn ticket_history<'gc>(a: &mut Activation<'_, 'gc>) -> Result<Value<'gc>, Error<'gc>> {
    let s = state().lock().unwrap();
    if s.winner == 0 {
        return Ok(Value::from(crate::avm1::ArrayBuilder::empty(a)));
    }
    let proto = a.prototypes().object;
    let meta = Object::new(a.strings(), Some(proto));
    let id = AvmString::new_utf8(a.gc(), "id");
    meta.set(id, string(a, &s.path), a)?;
    let name = map_by_path(&s.path).map(|m| m.name.as_str()).unwrap_or(&s.path);
    let columns = [Value::from(meta), string(a, name), string(a, &s.tickets[0].to_string()), string(a, &s.tickets[1].to_string())];
    let row = crate::avm1::ArrayBuilder::new(a).with(columns);
    let list = Object::new(a.strings(), Some(proto));
    list.set(id, string(a, "ticketHistory"), a)?;
    let header = crate::avm1::ArrayBuilder::new(a).with([Value::from(list)]);
    header.set(AvmString::new_utf8(a.gc(), "totalCount"), Value::from(1.0), a)?;
    Ok(Value::from(crate::avm1::ArrayBuilder::new(a).with([Value::from(header), Value::from(row)])))
}

pub fn methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
 ("hasMap",has_map),("getMapPath",path),("getPreviousMapPath",previous_path),("getPreviousMapName",name),("getPreviousMapGameMode",mode),("getPreviousMapGameModeName",mode_name),("getPreviousMapSize",size),
 ("getPreviousTeamName",face_team),("getTeamName",face_team),("getWinningTeam",winner),("getMyTeam",one),("getTicketHistorySum",tickets),
 ("getMapName",name),("getMapSize",size),("getMapDescription",description),
 ("getMapGameMode",mode),("getMapGameModeName",mode_name),("getMapGameModeDescription",mode_description),
 ("getIsOver",is_over),("getSponsorLogoUrl",empty)
]}
fn server_name<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(string(a,"Local Singleplayer"))}
pub fn server_methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
 ("getServerName",server_name),("getWelcomeMessage",empty),("getSponsorLogoUrl",empty)
]}
