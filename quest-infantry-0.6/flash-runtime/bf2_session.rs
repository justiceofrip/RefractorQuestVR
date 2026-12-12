//! Host session state and BF2's original MessageHandler dialogs.
use super::*;
use std::sync::{Mutex,atomic::{AtomicBool,Ordering}};
static IN_GAME:AtomicBool=AtomicBool::new(false);
pub(super) fn game_running()->bool{IN_GAME.load(Ordering::Relaxed)}
struct Message {text:String,kind:i32,code:i32}
fn messages()->&'static Mutex<Vec<Message>>{
    static DATA:OnceLock<Mutex<Vec<Message>>>=OnceLock::new();
    DATA.get_or_init(||Mutex::new(Vec::new()))
}
pub fn update(context:&mut crate::context::UpdateContext<'_>,running:bool,text:&str){
    use crate::display_object::TDisplayObject;
    IN_GAME.store(running,Ordering::Relaxed);
    if !text.is_empty(){messages().lock().unwrap().push(Message{text:text.into(),kind:1,code:0});}
    let Some(root)=context.stage.root_clip().and_then(|c|c.object1())else{return;};
    let Some(mut a)=Activation::try_from_stub(context,crate::avm1::activation::ActivationIdentifier::root("[bf2 host session]"))else{return;};
    let page=storage().lock().unwrap().get("currentFrameName").cloned().unwrap_or("none".into());
    storage().lock().unwrap().insert("disconnectPressed".into(),"false".into());
    for (method,arg) in [("hidePopup",None),("goFurtherUpdate",Some(page))]{
        let key=AvmString::new_utf8(a.gc(),method);
        let args:Vec<_>=arg.iter().map(|s|Value::from(AvmString::new_utf8(a.gc(),s))).collect();
        if let Err(e)=root.call_method(key,&args,&mut a,crate::avm1::function::ExecutionReason::FunctionCall){
            tracing::warn!(target:"bf2_bridge","session update: {e:?}");
        }
    }
    let key=AvmString::new_utf8(a.gc(),"messageHandler");
    if let Ok(Value::Object(handler))=root.get(key,&mut a){
        let label=AvmString::new_utf8(a.gc(),if text.is_empty(){"noMessage"}else{"error"});
        let method=AvmString::new_utf8(a.gc(),"gotoAndStop");
        let _=handler.call_method(method,&[label.into()],&mut a,crate::avm1::function::ExecutionReason::FunctionCall);
    }
}
pub fn is_running<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(IN_GAME.load(Ordering::Relaxed).into())}
pub fn disconnect<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    commands().lock().unwrap().push("disconnect".into());Ok(Value::Undefined)
}
fn count<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok((messages().lock().unwrap().len()as f64).into())}
fn text<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(AvmString::new_utf8(a.gc(),messages().lock().unwrap().last().map(|m|m.text.as_str()).unwrap_or("")).into())}
fn kind<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(messages().lock().unwrap().last().map(|m|m.kind).unwrap_or(0).into())}
fn code<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{Ok(messages().lock().unwrap().last().map(|m|m.code).unwrap_or(0).into())}
fn remove<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{messages().lock().unwrap().pop();Ok(Value::Undefined)}
fn clear<'gc>(_:&mut Activation<'_,'gc>,_:Object<'gc>,_:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{messages().lock().unwrap().clear();Ok(Value::Undefined)}
fn raise<'gc>(a:&mut Activation<'_,'gc>,_:Object<'gc>,v:&[Value<'gc>])->Result<Value<'gc>,Error<'gc>>{
    let text=v.first().unwrap_or(&Value::Undefined).coerce_to_string(a)?.to_string();
    let kind=v.get(1).unwrap_or(&Value::from(1)).coerce_to_i32(a)?;
    let code=v.get(2).unwrap_or(&Value::from(0)).coerce_to_i32(a)?;
    messages().lock().unwrap().push(Message{text,kind,code});Ok(Value::Undefined)
}
pub fn methods()->&'static[(&'static str,crate::avm1::function::NativeFunction)]{&[
    ("getNumMessages",count),("getLastText",text),("getLastType",kind),("getLastCode",code),
    ("removeLast",remove),("clear",clear),("raiseMessage",raise)
]}
