// BF2 Quest Engine Test. Native Android/OpenXR integration milestone.
// xr_linear.h: Khronos Apache-2.0. stb_image: upstream dual MIT/public-domain.
#include <jni.h>
#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/asset_manager.h>
#include <android/keycodes.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <xr_linear.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <vector>
#include "bf2_world.h"
#include "native_audio.h"
#include "installed_maps.h"
#include "menu_sounds.h"
#include "weapon_visual.h"
#include "held_visual.h"
#include "soldier_visual.h"
#include "hud_visual.h"
#include "scene.h"
#include "eye_target.h"
#include "menu_worker.h"
#include "menu_visual.h"
#include "vr_settings_panel.h"
#include "room_follow.h"
#include "firing_camera.h"
#include "controller_feedback.h"
#include <sstream>
#include <stb_image.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO,"BF2Quest",__VA_ARGS__)
static void check(XrResult r,const char* call){if(XR_FAILED(r)){LOG("ERROR %s = %d",call,r);throw std::runtime_error(call);}}
#define XR(call) check(call,#call)
static XrPosef identity(){return {{0,0,0,1},{0,0,0}};}
static XrQuaternionf yawQuat(float a){return {0,sinf(a*.5f),0,cosf(a*.5f)};}
static XrVector3f rotate(XrQuaternionf q,XrVector3f v){XrVector3f out;XrQuaternionf_RotateVector3f(&out,&q,&v);return out;}
static float yawOf(XrQuaternionf q){auto f=rotate(q,{0,0,-1});return atan2f(-f.x,-f.z);}
struct Eye{XrSwapchain swap=XR_NULL_HANDLE;uint32_t w=0,h=0;std::vector<XrSwapchainImageOpenGLESKHR> images;EyeTarget target;};
#include "vehicle_seat_wheel.h"
#include "vehicle_buttons.h"
#include "gameplay_analog.h"
#include "vehicle_view.h"
#include "seated_tracking_reference.h"
#include "mounted_seat_view.h"
#include "ground_driver_pose.h"
#include "portal_hub.h"
#include "portal_visual.h"
struct App{
 android_app* android;Scene scene,equipmentScene,flagScene;HeldVisual heldVisual;BodySlots bodySlots;EGLDisplay display=EGL_NO_DISPLAY;EGLContext context=EGL_NO_CONTEXT;EGLSurface surface=EGL_NO_SURFACE;EGLConfig config{};
 enum class Ui { Portal, Frontend, Loading, Results, Deployment, Playing };
 Ui ui=Ui::Portal,returnUi=Ui::Deployment;bool sessionActive=false,hasPlayer=false;
 refractor::portal::PortalHub portalHub;
 refractor::portal::PortalVisual portalVisual;
 refractor::portal::PortalTheme portalTheme;
 std::optional<refractor::portal::PortalLaunchRequest> pendingPortalLaunch;
 const LevelChoice* selectedLevel=nullptr;
 std::string baseDirectory;
 float effectsTime=0;
 GeneralOptions generalOptions;VideoOptions videoOptions;
 MenuWorker nativeMenu;MenuVisual menuVisual;MenuControls menuControls;MenuClick menuClick;MenuPanel menuPanel;MenuHit menuCursor;
 VrSettingsPanel vrSettings;MenuPanel vrPanel=VrSettingsPanel::geometry();
 VehicleSeatWheel seatWheel;
 VehicleButtons vehicleButtons;
 VehicleFreeLook freeLook;
 GroundSeatCamera groundSeat;
 SeatedTrackingReference seatedReference;
 TrackingOriginChanges originChanges;
 MountedSeatView gunner;
 GroundDriverInput groundDriverInput;
 std::chrono::steady_clock::time_point lastVehicleLookSample{};
 std::uint64_t previousVehicleSeat=0;
 XrAction seatWheelAction=XR_NULL_HANDLE;
 std::vector<std::uint8_t> vrPixels,vrUpload;
 XrSwapchain vrSwap=XR_NULL_HANDLE;int64_t vrFormat=0;bool vrImageReady=false;
 std::vector<XrSwapchainImageOpenGLESKHR> vrImages;
 bool recenterRequested=false,blockMenuTrigger=false;
 std::uint64_t slotOrigin=0;
 int lastSlotHover=-1;
 CleanVR::CombatFeedback::Priority hapticPriority;
 CleanVR::CombatFeedback::Shots handheldShots;
 HandheldFiringCamera firingCamera;
 bool menuActive()const{return ui!=Ui::Playing||vrSettings.active();}
 bool flashMenuActive()const{return ui==Ui::Frontend||ui==Ui::Loading||ui==Ui::Results;}
 void show(Ui next){
  nativeMenu.input(menuClick.release());ui=next;menuPanel.invalidate();
  if(next!=Ui::Loading)audio.music.select((next==Ui::Frontend||next==Ui::Portal)&&!sessionActive?"frontend":"");
  if(world){world->pauseWeapon();if(next!=Ui::Deployment)world->originalHud().hideDeployment();}
  audio.silence();grabWasHeld=true;gameplayButtons={};
 }
 std::mutex loadMutex;double loadProgress=0,sentLoadProgress=-1;std::string loadStage="Opening map archives",loadFailure;
 std::future<std::unique_ptr<Bf2World>> worldLoad;std::unique_ptr<Bf2World> world;
 MenuSounds menuSounds;NativeAudio audio;WeaponVisual weaponVisual;SoldierLightmap soldierLightmap;SoldierVisual soldierVisual,friendlyVisual;HudVisual originalHudVisual;bool audioFocused=true;
 std::minstd_rand audioRandom{std::random_device{}()};
 XrInstance instance=XR_NULL_HANDLE;XrSystemId system=XR_NULL_SYSTEM_ID;XrSession session=XR_NULL_HANDLE;XrSpace local=XR_NULL_HANDLE,viewSpace=XR_NULL_HANDLE;
 XrActionSet actionSet=XR_NULL_HANDLE;XrAction gripAction=XR_NULL_HANDLE,stickAction=XR_NULL_HANDLE,resetAction=XR_NULL_HANDLE,jumpAction=XR_NULL_HANDLE,sprintAction=XR_NULL_HANDLE;
 XrAction triggerAction=XR_NULL_HANDLE,reloadAction=XR_NULL_HANDLE,hapticAction=XR_NULL_HANDLE,startAction=XR_NULL_HANDLE,grabAction=XR_NULL_HANDLE,alternateAction=XR_NULL_HANDLE,modeAction=XR_NULL_HANDLE,aimAction=XR_NULL_HANDLE;
 std::array<XrSpace,2> aimSpaces{};bool grabWasHeld=true,vehicleGripArmed=false;
 GameplayAnalogButtons gameplayButtons;
 TorsoHeading movementHeading;
 EquipmentCycleInput equipmentCycle;
 QuestManualReload manualReload;
 std::map<std::string,std::array<PcmClip,2>> magazineSounds;
 std::array<XrPath,2>hands{};std::array<XrSpace,2>grips{};std::array<Eye,2>eyes;bool running=false,focused=false,exit=false,resumed=false,calibrated=false,snapReady=true;
 float navX=0,navY=0,navZ=0,navYaw=0;XrVector3f calibration{};XrPosef referencePose=identity();XrTime lastTime=0,lastRoundTime=0;uint64_t frames=0;std::chrono::steady_clock::time_point logTime=std::chrono::steady_clock::now();
 explicit App(android_app* a):android(a){}
 XrPath path(const char* s){XrPath p;XR(xrStringToPath(instance,s,&p));return p;}
 void initialize(){
  PFN_xrInitializeLoaderKHR initLoader=nullptr;XR(xrGetInstanceProcAddr(XR_NULL_HANDLE,"xrInitializeLoaderKHR",(PFN_xrVoidFunction*)&initLoader));
  XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};loader.applicationVM=android->activity->vm;loader.applicationContext=android->activity->clazz;XR(initLoader((XrLoaderInitInfoBaseHeaderKHR*)&loader));
  const char* extensions[]={XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
  XrInstanceCreateInfoAndroidKHR ai{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};ai.applicationVM=android->activity->vm;ai.applicationActivity=android->activity->clazz;
  XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};ci.next=&ai;strcpy(ci.applicationInfo.applicationName,"Refractor VR Portal");ci.applicationInfo.applicationVersion=8;strcpy(ci.applicationInfo.engineName,"OpenBattlefield2-RefractorQuest");ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);ci.enabledExtensionCount=2;ci.enabledExtensionNames=extensions;XR(xrCreateInstance(&ci,&instance));
  XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};XR(xrGetInstanceProperties(instance,&ip));LOG("OpenXR runtime=%s",ip.runtimeName);
  XrSystemGetInfo si{XR_TYPE_SYSTEM_GET_INFO};si.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;XR(xrGetSystem(instance,&si,&system));
  PFN_xrGetOpenGLESGraphicsRequirementsKHR getReq=nullptr;XR(xrGetInstanceProcAddr(instance,"xrGetOpenGLESGraphicsRequirementsKHR",(PFN_xrVoidFunction*)&getReq));XrGraphicsRequirementsOpenGLESKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};XR(getReq(instance,system,&req));
  display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(display==EGL_NO_DISPLAY||!eglInitialize(display,nullptr,nullptr))throw std::runtime_error("EGL display");
  eglBindAPI(EGL_OPENGL_ES_API);EGLint attrs[]={EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,0,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};EGLint num=0;
  if(!eglChooseConfig(display,attrs,&config,1,&num)||!num)throw std::runtime_error("EGL config");
  EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};context=eglCreateContext(display,config,EGL_NO_CONTEXT,ca);EGLint pa[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};surface=eglCreatePbufferSurface(display,config,pa);
  if(context==EGL_NO_CONTEXT||surface==EGL_NO_SURFACE||!eglMakeCurrent(display,surface,surface,context))throw std::runtime_error("EGL context");
  GLint major=0,minor=0;glGetIntegerv(GL_MAJOR_VERSION,&major);glGetIntegerv(GL_MINOR_VERSION,&minor);if(XR_MAKE_VERSION(major,minor,0)<req.minApiVersionSupported)throw std::runtime_error("GLES version");LOG("GPU %s / %s",glGetString(GL_RENDERER),glGetString(GL_VERSION));
  XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};binding.display=display;binding.config=config;binding.context=context;
  XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};sci.next=&binding;sci.systemId=system;XR(xrCreateSession(instance,&sci,&session));
  XrReferenceSpaceCreateInfo ri{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};ri.poseInReferenceSpace=identity();ri.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;XR(xrCreateReferenceSpace(session,&ri,&local));ri.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_VIEW;XR(xrCreateReferenceSpace(session,&ri,&viewSpace));
  createInput();createEyes();
  if(!android->activity->internalDataPath)throw std::runtime_error("Private application data directory unavailable");
  std::string base=android->activity->internalDataPath;
  questOpenLog(base);LOG("BUILD Refractor VR Portal 0.8 (BF2 + BF2142 Standalone)");
  baseDirectory=base;setEquipmentArmy("us");
  portalHub.loadFromDataDirectory(base);
  portalVisual.initialize(base);
  weaponVisual.initialize(base);
  flagScene.load(base+"/karkand-flags.bfq");flagScene.environment=scene.environment;flagScene.equipmentOptions(videoOptions);
  friendlyVisual.load(base,2);friendlyVisual.setEnvironment(scene.environment);
  soldierVisual.load(base);soldierVisual.setEnvironment(scene.environment);originalHudVisual.initialize(eyes[0].target.colorFormat());
  friendlyVisual.options(videoOptions);soldierVisual.options(videoOptions);
  menuSounds.load(base);audio.music.load(base);audio.music.select("frontend");
  constexpr const char* magazineModels[]={
#include "pcvr/DetachableMagazineModels.inl"
  };
  for(const char* model:magazineModels){
   auto& clips=magazineSounds[model];
   for(size_t i=0;i<clips.size();++i){
    auto& clip=clips[i];clip.assetPath="reload_audio/"+std::string(model)+"-"+std::to_string(i)+".pcm";
    std::unique_ptr<AAsset,decltype(&AAsset_close)> asset(AAssetManager_open(android->activity->assetManager,clip.assetPath.c_str(),AASSET_MODE_BUFFER),AAsset_close);
    if(!asset)throw std::runtime_error("Missing PCVR cue "+clip.assetPath);
    const auto size=AAsset_getLength(asset.get());
    const auto* raw=static_cast<const std::uint8_t*>(AAsset_getBuffer(asset.get()));
    if(!raw||size<=0||size>44100||size%2)throw std::runtime_error("Invalid PCVR cue "+clip.assetPath);
    clip.rate=22050;clip.channels=1;clip.samples.resize(size/2);
    for(size_t n=0;n<clip.samples.size();++n)
     clip.samples[n]=std::int16_t(raw[2*n]|(std::uint16_t(raw[2*n+1])<<8))/32768.f;
   }
  }
  if(!audio.start())LOG("AUDIO menu output unavailable");
  std::unique_ptr<AAsset,decltype(&AAsset_close)> font(AAssetManager_open(android->activity->assetManager,"vr-panel.bfg",AASSET_MODE_BUFFER),AAsset_close);
  if(!font)throw std::runtime_error("PCVR settings font missing from APK");
  const auto* bytes=static_cast<const std::uint8_t*>(AAsset_getBuffer(font.get()));
  if(!bytes)throw std::runtime_error("PCVR settings font unavailable");
  vrSettings.initialize(base+"/vr-settings.txt",{bytes,bytes+AAsset_getLength(font.get())});
  std::unique_ptr<AAsset,decltype(&AAsset_close)> wheel(AAssetManager_open(android->activity->assetManager,"seat-wheel.rgba",AASSET_MODE_BUFFER),AAsset_close);
  if(!wheel)throw std::runtime_error("Missing PCVR vehicle seat wheel");
  seatWheel.load(static_cast<const std::uint8_t*>(AAsset_getBuffer(wheel.get())),AAsset_getLength(wheel.get()));
  menuVisual.initialize();nativeMenu.start(base,base);
 }
 void loadLevel(const LevelChoice& selected){
  weaponVisual.clearCountermeasureSprites();
  // A cancelled briefing may still have a CPU load in flight. Finish it before
  // reusing the progress fields. All GLES objects live on this render thread.
  if(worldLoad.valid())worldLoad.wait();
  worldLoad={};if(!audio.start())LOG("AUDIO loading menu output unavailable");world.reset();audioFocused=false;
  selectedLevel=&selected;effectsTime=0;loadFailure.clear();loadProgress=0;loadStage="Opening map archives";sentLoadProgress=-1;
  scene.destroy();scene=Scene{};
  originalHudVisual.destroy();originalHudVisual=HudVisual{};originalHudVisual.initialize(eyes[0].target.colorFormat());
  try{
   scene.load(baseDirectory+"/"+selected.stem+".bfq");
   if(!scene.map)throw std::runtime_error("The selected scene does not contain map geometry");
   scene.map->options(videoOptions);
   scene.environment.viewDistance=scene.nativeViewDistance*videoOptions.distance;
   flagScene.environment=scene.environment;soldierVisual.setEnvironment(scene.environment);friendlyVisual.setEnvironment(scene.environment);
   const WorldPoint origin{scene.spawn[0],scene.spawn[1],scene.spawn[2]};
   worldLoad=std::async(std::launch::async,[this,origin,selected]{auto result=std::make_unique<Bf2World>();
    result->load(baseDirectory,origin,[this](double p,const char* stage){std::lock_guard lock(loadMutex);loadProgress=p;loadStage=stage;},selected);return result;});
  }catch(const std::exception& error){loadFailure=error.what();LOG("MAP LOAD FAILED: %s",loadFailure.c_str());}
 }
 void createInput(){
  XrActionSetCreateInfo ci{XR_TYPE_ACTION_SET_CREATE_INFO};strcpy(ci.actionSetName,"viewer");strcpy(ci.localizedActionSetName,"Scene viewer");XR(xrCreateActionSet(instance,&ci,&actionSet));
  hands={path("/user/hand/left"),path("/user/hand/right")};
  auto create=[&](const char* name,XrActionType type){XrAction a;XrActionCreateInfo ac{XR_TYPE_ACTION_CREATE_INFO};strcpy(ac.actionName,name);strcpy(ac.localizedActionName,name);ac.actionType=type;ac.countSubactionPaths=2;ac.subactionPaths=hands.data();XR(xrCreateAction(actionSet,&ac,&a));return a;};
  gripAction=create("grip_pose",XR_ACTION_TYPE_POSE_INPUT);stickAction=create("thumbstick",XR_ACTION_TYPE_VECTOR2F_INPUT);resetAction=create("reset_view",XR_ACTION_TYPE_BOOLEAN_INPUT);jumpAction=create("jump",XR_ACTION_TYPE_BOOLEAN_INPUT);sprintAction=create("sprint",XR_ACTION_TYPE_BOOLEAN_INPUT);
  triggerAction=create("fire",XR_ACTION_TYPE_FLOAT_INPUT);reloadAction=create("reload",XR_ACTION_TYPE_BOOLEAN_INPUT);hapticAction=create("weapon_haptic",XR_ACTION_TYPE_VIBRATION_OUTPUT);
  startAction=create("open_menu",XR_ACTION_TYPE_BOOLEAN_INPUT);grabAction=create("grab_item",XR_ACTION_TYPE_FLOAT_INPUT);alternateAction=create("alternate_use",XR_ACTION_TYPE_FLOAT_INPUT);modeAction=create("fire_mode",XR_ACTION_TYPE_BOOLEAN_INPUT);aimAction=create("menu_pointer",XR_ACTION_TYPE_POSE_INPUT);
  std::vector<XrActionSuggestedBinding> bindings={{gripAction,path("/user/hand/left/input/grip/pose")},{gripAction,path("/user/hand/right/input/grip/pose")},{stickAction,path("/user/hand/left/input/thumbstick")},{stickAction,path("/user/hand/right/input/thumbstick")},{jumpAction,path("/user/hand/right/input/a/click")},{resetAction,path("/user/hand/left/input/x/click")},{sprintAction,path("/user/hand/left/input/thumbstick/click")}};
  bindings.push_back({triggerAction,path("/user/hand/right/input/trigger/value")});
  bindings.push_back({reloadAction,path("/user/hand/right/input/b/click")});
  bindings.push_back({hapticAction,path("/user/hand/right/output/haptic")});
  bindings.push_back({hapticAction,path("/user/hand/left/output/haptic")});
  bindings.push_back({startAction,path("/user/hand/left/input/menu/click")});
  bindings.push_back({grabAction,path("/user/hand/left/input/squeeze/value")});
  bindings.push_back({grabAction,path("/user/hand/right/input/squeeze/value")});
  bindings.push_back({alternateAction,path("/user/hand/left/input/trigger/value")});
  seatWheelAction=create("vehicle_seat_wheel",XR_ACTION_TYPE_BOOLEAN_INPUT);
  bindings.push_back({seatWheelAction,path("/user/hand/left/input/y/click")});
  bindings.push_back({modeAction,path("/user/hand/right/input/thumbstick/click")});
  bindings.push_back({aimAction,path("/user/hand/left/input/aim/pose")});
  bindings.push_back({aimAction,path("/user/hand/right/input/aim/pose")});
  XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};sb.interactionProfile=path("/interaction_profiles/oculus/touch_controller");sb.countSuggestedBindings=bindings.size();sb.suggestedBindings=bindings.data();XR(xrSuggestInteractionProfileBindings(instance,&sb));
  for(int h=0;h<2;h++){XrActionSpaceCreateInfo as{XR_TYPE_ACTION_SPACE_CREATE_INFO};as.action=gripAction;as.subactionPath=hands[h];as.poseInActionSpace=identity();XR(xrCreateActionSpace(session,&as,&grips[h]));}
  for(int h=0;h<2;h++){
   XrActionSpaceCreateInfo aimInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};aimInfo.action=aimAction;aimInfo.subactionPath=hands[h];aimInfo.poseInActionSpace=identity();XR(xrCreateActionSpace(session,&aimInfo,&aimSpaces[h]));
  }
  XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};attach.countActionSets=1;attach.actionSets=&actionSet;XR(xrAttachSessionActionSets(session,&attach));
 }
 void createEyes(){
  uint32_t count=0;XR(xrEnumerateViewConfigurationViews(instance,system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,0,&count,nullptr));if(count!=2)throw std::runtime_error("stereo views required");
  std::vector<XrViewConfigurationView> configs(count,{XR_TYPE_VIEW_CONFIGURATION_VIEW});XR(xrEnumerateViewConfigurationViews(instance,system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,count,&count,configs.data()));
  uint32_t nf=0;XR(xrEnumerateSwapchainFormats(session,0,&nf,nullptr));std::vector<int64_t>formats(nf);XR(xrEnumerateSwapchainFormats(session,nf,&nf,formats.data()));int64_t format=0;
  for(auto candidate:{GL_SRGB8_ALPHA8,GL_RGBA8})if(std::find(formats.begin(),formats.end(),candidate)!=formats.end()){format=candidate;break;}if(!format)throw std::runtime_error("color format unsupported");
  vrFormat=format;
  for(int e=0;e<2;e++){
   Eye& eye=eyes[e];eye.w=configs[e].recommendedImageRectWidth;eye.h=configs[e].recommendedImageRectHeight;
   XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};ci.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;ci.format=format;ci.sampleCount=1;ci.width=eye.w;ci.height=eye.h;ci.faceCount=1;ci.arraySize=1;ci.mipCount=1;XR(xrCreateSwapchain(session,&ci,&eye.swap));
   uint32_t n=0;XR(xrEnumerateSwapchainImages(eye.swap,0,&n,nullptr));eye.images.resize(n,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});XR(xrEnumerateSwapchainImages(eye.swap,n,&n,(XrSwapchainImageBaseHeader*)eye.images.data()));
   eye.target.create(eye.w,eye.h,format);LOG("EYE %d %ux%u format=%lld images=%u",e,eye.w,eye.h,(long long)format,n);
  }
  std::string displayMode=std::to_string(eyes[0].w)+"x"+std::to_string(eyes[0].h)+" per eye";setenv("BF2_QUEST_DISPLAY",displayMode.c_str(),1);
 }
 void alignTracking(const XrPosef& head,float facing){
  bodySlots.invalidate();
  freeLook={};gunner={};groundSeat={};
  groundDriverInput.reset();
  lastVehicleLookSample={};
  referencePose=head;calibration=head.position;navYaw=facing-yawOf(head.orientation);
 }
 CleanVR::Mat renderHull(const RoundAsset& vehicle)const{
  auto hull=driverPoseMatrix(vehicle.transform());
  const auto origin=world->toRender(vehicle.position);
  CleanVR::SetPosition(hull,{origin.x,origin.y,-origin.z});
  return hull;
 }
 XrPosef worldPose(const XrPosef& pose){
  if(world&&world->inVehicle()){
   const auto bf=driverPoseMatrix(world->vehicleCamera());
   const int seat=world->occupiedSeat();
   const auto index=*world->occupiedVehicleIndex();
   const auto& vehicle=world->roundAssets().at(index);
   const auto seatKey=1+index*8+seat;
   const auto& rig=*vehicle.driver;
   auto base=bf;
   if(world->aimedVehicleSeat()){
    const bool pitchOnly=seat?rig.passengers.at(seat-1).pitchOnlyAim:rig.pitchOnlyAim;
    const bool headAim=CleanVR::TurretMode(vrSettings.preferences().turretControl)==CleanVR::TurretControl::Head;
    base=gunner.base(seatKey,headAim,pitchOnly,bf,renderHull(vehicle),rig.aircraft);
   }else{
    if(!rig.aircraft)base=groundSeat.view(seatKey,bf,renderHull(vehicle));
    if(world->freeLookSeat())base=freeLook.apply(base);
   }
   const auto eye=CleanVR::Compose(base,seatedReference.pose,bf2Pose(pose),1.f);
   return openXrPose(eye);
  }
  return standingWorldPose(pose,{yawQuat(navYaw),{navX,navY,navZ}},calibration,standingTrackingHeight);
 }
 void events(){
  XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
  while(xrPollEvent(instance,&event)==XR_SUCCESS){
   if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){auto state=((XrEventDataSessionStateChanged*)&event)->state;LOG("SESSION state=%d",state);focused=state==XR_SESSION_STATE_FOCUSED;
    if(!focused)audio.suspend();
    if(state==XR_SESSION_STATE_READY){XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};bi.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;XR(xrBeginSession(session,&bi));running=true;}
    else if(state==XR_SESSION_STATE_STOPPING){running=false;XR(xrEndSession(session));lastTime=lastRoundTime=0;}
    else if(state==XR_SESSION_STATE_EXITING||state==XR_SESSION_STATE_LOSS_PENDING)exit=true;
   }else if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)exit=true;
   else if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
    const auto& change=*reinterpret_cast<const XrEventDataReferenceSpaceChangePending*>(&event);
    if(change.session==session && change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL)
     originChanges.times.insert(change.changeTime);
   }
   event={XR_TYPE_EVENT_DATA_BUFFER};
  }
 }
 std::string equipmentArmy;
 void setEquipmentArmy(std::string_view army){
  if(army==equipmentArmy)return;
  const auto path=baseDirectory+"/"+equipmentAssetPrefix(army);
  Scene nextScene;HeldVisual nextHeld;
  try{
   nextScene.load(path+"equipment.bfq");nextHeld.load(path+"held-poses.bfh",nextScene);
   nextScene.equipmentOptions(videoOptions);
  }catch(...){nextHeld.destroy();nextScene.destroy();throw;}
  heldVisual.destroy();equipmentScene.destroy();
  heldVisual=std::move(nextHeld);equipmentScene=std::move(nextScene);equipmentArmy=army;
 }
 void frame(){
  audio.music.setFocused(focused&&resumed);
  if(worldLoad.valid()&&worldLoad.wait_for(std::chrono::seconds(0))==std::future_status::ready){
   try{
    auto loaded=worldLoad.get();
    setEquipmentArmy(loaded->armyName(2));
    soldierVisual.load(baseDirectory,1,loaded->armyName(1));
    friendlyVisual.load(baseDirectory,2,loaded->armyName(2));
    soldierVisual.setEnvironment(scene.environment);friendlyVisual.setEnvironment(scene.environment);
    soldierVisual.options(videoOptions);friendlyVisual.options(videoOptions);
    soldierLightmap.load(*loaded);
    soldierVisual.setLighting(*loaded,soldierLightmap);
    friendlyVisual.setLighting(*loaded,soldierLightmap);
    world=std::move(loaded);
    world->equipment().autoReload(generalOptions.autoReload());world->originalHud().options(generalOptions);if(!audio.start(&world->mapAmbience(),&world->vehicleCabin(),world->spawnerCount(),&world->helicopterSounds(),&world->fixedWingSounds()))LOG("AUDIO output unavailable");LOG("READY: selected standalone Singleplayer map");
   }
   catch(const std::exception& e){loadFailure=e.what();LOG("MAP LOAD FAILED: %s",loadFailure.c_str());}
  }
  if(ui==Ui::Loading){
   if(!loadFailure.empty()){nativeMenu.loading("",0,false,"");show(Ui::Frontend);nativeMenu.session(false,"The map could not be loaded: "+loadFailure);}
   else{std::lock_guard lock(loadMutex);const auto progress=world?1.:std::min(.99,loadProgress);if(progress!=sentLoadProgress){nativeMenu.loading(selectedLevel->id(),progress,world!=nullptr,loadStage);sentLoadProgress=progress;}}
  }
  XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};XrFrameState state{XR_TYPE_FRAME_STATE};XR(xrWaitFrame(session,&wi,&state));
  XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};XR(xrBeginFrame(session,&bi));
  const auto flags=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
  XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};XR(xrLocateSpace(viewSpace,local,state.predictedDisplayTime,&head));
  bool headValid=(head.locationFlags&flags)==flags;
  const double frameSeconds=lastTime?(state.predictedDisplayTime-lastTime)*1e-9:0.;
  float dt=std::clamp(frameSeconds,0.,.05);lastTime=state.predictedDisplayTime;
  std::array<XrVector2f,2>sticks{};bool reset=false,jump=false,sprint=false,reload=false,fire=false,start=false,grab=false,alternate=false,mode=false,rightStickHeld=false,triggerAvailable=false;float triggerValue=0,leftSqueeze=0,rightSqueeze=0;
  bool leftTriggerAvailable=false;
  float leftTriggerValue=0;
  bool seatY=false,utilityX=false,seatButtonAvailable=false,rightClickAvailable=false;
  bool menuButtonAvailable=false,leftClickAvailable=false;
  bool squeezeActive[2]{};
  if(focused&&resumed){
   XrActiveActionSet active{actionSet,XR_NULL_PATH};XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};sync.countActiveActionSets=1;sync.activeActionSets=&active;XR(xrSyncActions(session,&sync));
   for(int h=0;h<2;h++){
    XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};gi.subactionPath=hands[h];gi.action=stickAction;
    XrActionStateVector2f st{XR_TYPE_ACTION_STATE_VECTOR2F};XR(xrGetActionStateVector2f(session,&gi,&st));if(st.isActive)sticks[h]=st.currentState;
    XrActionStateBoolean button{XR_TYPE_ACTION_STATE_BOOLEAN};
    gi.action=jumpAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));jump|=button.isActive&&button.currentState&&button.changedSinceLastSync;
    if(h==0){
     gi.action=sprintAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));
     leftClickAvailable=button.isActive;sprint=leftClickAvailable&&button.currentState;
     gi.action=grabAction;XrActionStateFloat squeeze{XR_TYPE_ACTION_STATE_FLOAT};XR(xrGetActionStateFloat(session,&gi,&squeeze));if(squeeze.isActive)leftSqueeze=squeeze.currentState;
     squeezeActive[0]=squeeze.isActive;
     gi.action=seatWheelAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));
     seatButtonAvailable=button.isActive;seatY=seatButtonAvailable&&button.currentState;
     gi.action=resetAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));
     utilityX=button.isActive&&button.currentState;
     gi.action=alternateAction;XrActionStateFloat alt{XR_TYPE_ACTION_STATE_FLOAT};XR(xrGetActionStateFloat(session,&gi,&alt));
     leftTriggerAvailable=alt.isActive&&std::isfinite(alt.currentState);
     leftTriggerValue=alt.currentState;
     gi.action=startAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));
     menuButtonAvailable=button.isActive;start=menuButtonAvailable&&button.currentState;}
    if(h==1){
     gi.action=grabAction;XrActionStateFloat grip{XR_TYPE_ACTION_STATE_FLOAT};XR(xrGetActionStateFloat(session,&gi,&grip));
     squeezeActive[1]=grip.isActive;if(grip.isActive)rightSqueeze=grip.currentState;
     gi.action=modeAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));rightClickAvailable=button.isActive;rightStickHeld=button.isActive&&button.currentState;
     gi.action=reloadAction;button={XR_TYPE_ACTION_STATE_BOOLEAN};XR(xrGetActionStateBoolean(session,&gi,&button));reload=button.isActive&&button.currentState&&button.changedSinceLastSync;
     gi.action=triggerAction;XrActionStateFloat trigger{XR_TYPE_ACTION_STATE_FLOAT};XR(xrGetActionStateFloat(session,&gi,&trigger));triggerAvailable=trigger.isActive&&std::isfinite(trigger.currentState);triggerValue=triggerAvailable?trigger.currentState:0;
    }
   }
  }
  const auto inputMillis=std::uint64_t(state.predictedDisplayTime/1000000);
  auto pulseHand=[&](int hand,float strength,unsigned ms,unsigned priority){
   if(!focused||!resumed||hand<0||hand>1||strength<=0||!ms||!hapticPriority.Accept(hand,priority,inputMillis,ms))return;
   XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO};info.action=hapticAction;info.subactionPath=hands[hand];
   XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION};vibration.amplitude=std::min(strength,1.f);
   vibration.frequency=XR_FREQUENCY_UNSPECIFIED;vibration.duration=std::clamp(ms,1u,250u)*1000000LL;
   xrApplyHapticFeedback(session,&info,(const XrHapticBaseHeader*)&vibration);
  };
  const bool overlayWasOpen=vrSettings.active();
  const auto gesture=menuControls.update({focused&&resumed&&headValid,start,sprint,rightStickHeld,flashMenuActive(),false,
                                          !menuActive(),menuButtonAvailable,leftClickAvailable,rightClickAvailable},inputMillis);
  const auto& preferences=vrSettings.preferences();
  if(blockMenuTrigger&&triggerAvailable&&triggerValue<=.4f)blockMenuTrigger=false;
  if(!overlayWasOpen&&gesture.recenter)recenterRequested=true;
  mode=gesture.rightTap;sprint=sprint&&!gesture.suppressStickActions;
  if(overlayWasOpen&&(reload||gesture.vrSettings)){
   vrSettings.close();recenterRequested=true;reload=fire=mode=jump=false;blockMenuTrigger=true;
  }else if(gesture.vrSettings){
   vrSettings.open();vrImageReady=false;vrPanel.invalidate();nativeMenu.input(menuClick.release());
   if(world)world->pauseWeapon();audio.silence();
  }else if(!overlayWasOpen){
   if(gesture.escape){if(ui==Ui::Loading||ui==Ui::Results)nativeMenu.escape();else if(ui==Ui::Frontend&&sessionActive)show(returnUi);else if(ui!=Ui::Frontend){returnUi=ui;show(Ui::Frontend);}else nativeMenu.escape();}
   if(gesture.kit&&sessionActive&&world){if(ui==Ui::Deployment&&hasPlayer&&world->encounter().alive())show(Ui::Playing);else show(Ui::Deployment);}
  }
  const bool runtimeRecenter=originChanges.due(state.predictedDisplayTime);
  reset=recenterRequested||runtimeRecenter;
  if(headValid&&(!calibrated||reset)){
   ++slotOrigin;handheldShots={};lastSlotHover=-1;
   float facing=calibrated&&world&&hasPlayer&&!world->inVehicle()?movementHeading.yaw():0.f;
   seatedReference.recenter(bf2Pose(head.pose));
   alignTracking(head.pose,facing);calibrated=true;
   recenterRequested=false;
   originChanges.appliedThrough(state.predictedDisplayTime);
   if(world)world->pauseWeapon();heldVisual.resetTracking();nativeMenu.input(menuClick.release());menuPanel.invalidate();vrPanel.invalidate();audio.silence();
   LOG("Recentered tracking without resetting the round");
  }
  if(calibrated&&headValid&&focused&&resumed&&!menuActive()){
   const float turn=preferences.turn(sticks[1].x,sticks[1].y,dt,gesture.suppressStickActions||overlayWasOpen||(world&&world->inVehicle()),snapReady);
   if(turn!=0){
    // Rotate the tracking origin about the current head, preserving its place.
    // Body translation belongs to the physics adapter, so do not change it here.
    const auto oldOffset=rotate(yawQuat(navYaw),{head.pose.position.x-calibration.x,0,head.pose.position.z-calibration.z});
    navYaw+=turn;
    const auto newOffset=rotate(yawQuat(-navYaw),oldOffset);
    calibration.x=head.pose.position.x-newOffset.x;calibration.z=head.pose.position.z-newOffset.z;
   }
   float magnitude=hypotf(sticks[0].x,sticks[0].y);
   constexpr float moveDeadzone=.25f; // r194 vr_stereo.ini [input] move_deadzone.
   float gain=magnitude>moveDeadzone?std::min(1.f,(magnitude-moveDeadzone)/(1.f-moveDeadzone))/magnitude:0.f;
   float moveYaw=preferences.headMovement?navYaw+yawOf(head.pose.orientation):movementHeading.yaw();
   if(world){
    RoomStep room;
    if(preferences.roomscale && hasPlayer && gain==0 && !sprint && !gesture.suppressStickActions &&
       !overlayWasOpen && !reset && frameSeconds>0 && frameSeconds<=.1){
     const auto& p=head.pose.position;
     const auto offset=rotate(yawQuat(navYaw),{p.x-calibration.x,0,p.z-calibration.z});
     room=RoomStep::fromOffset(offset.x,offset.z,preferences.roomscaleRadius,moveYaw,
                               world->roomFollowSpeed(p.y-calibration.y));
    }
    if(hasPlayer&&world->encounter().alive()&&!world->inVehicle()&&frameSeconds>0&&frameSeconds<=.1)
     seatedReference.advanceOnFoot(bf2Pose(head.pose),preferences.headMovement&&(gain>0||sprint),
                                   preferences.snapTurn?-turn:0.f);
    const auto before=world->renderedFeet();
    world->advance(dt,sticks[0].y*gain+room.forward,sticks[0].x*gain+room.strafe,moveYaw,jump,sprint,head.pose.position.y-calibration.y);
    if(room.remaining>0){
     const auto after=world->renderedFeet();
     const float dx=after.x-before.x,dz=after.z-before.z;
     const float fraction=room.acceptedTravel(dx,dz);
     const auto shift=rotate(yawQuat(-navYaw),{dx*fraction,0,dz*fraction});
     calibration.x+=shift.x;calibration.z+=shift.z;
     referencePose.position.x+=shift.x;referencePose.position.z+=shift.z;
     seatedReference.acceptedRoomTravel({shift.x,0.f,-shift.z});
    }
   }
  }else if(world)world->pause();
  if(world){auto feet=world->renderedFeet();navX=feet.x;navY=feet.y;navZ=feet.z;}
  std::array<XrPosef,2>handWorld{},handLocal{},aimLocal{};std::array<bool,2>handValid{},aimValid{};
  const bool trackingReady=calibrated&&(!runtimeRecenter||headValid);
  for(int h=0;h<2&&focused&&trackingReady;h++){
   XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};gi.action=gripAction;gi.subactionPath=hands[h];XrActionStatePose poseState{XR_TYPE_ACTION_STATE_POSE};XR(xrGetActionStatePose(session,&gi,&poseState));
   if(poseState.isActive){XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};XR(xrLocateSpace(grips[h],local,state.predictedDisplayTime,&location));handValid[h]=(location.locationFlags&flags)==flags;if(handValid[h]){handLocal[h]=location.pose;handWorld[h]=worldPose(handLocal[h]);}}
   gi.action=aimAction;poseState={XR_TYPE_ACTION_STATE_POSE};XR(xrGetActionStatePose(session,&gi,&poseState));
   if(poseState.isActive){
    XrSpaceLocation aim{XR_TYPE_SPACE_LOCATION};XR(xrLocateSpace(aimSpaces[h],local,state.predictedDisplayTime,&aim));
    aimValid[h]=(aim.locationFlags&flags)==flags;if(aimValid[h])aimLocal[h]=aim.pose;
   }
  }
  auto placeAtSpawn=[&](){
   ++slotOrigin;handheldShots={};heldVisual.reset();lastSlotHover=-1;
   auto feet=world->renderedFeet();navX=feet.x;navY=feet.y;navZ=feet.z;
   alignTracking(head.pose,world->spawnHeading());
   for(int h=0;h<2;++h)if(handValid[h])handWorld[h]=worldPose(handLocal[h]);
   if(world->equipment().armed())audio.playHeld(world->weapon().definition.sounds[int(WeaponSound::Deploy)]);
  };
  for(auto command=nativeMenu.command();!command.empty();command=nativeMenu.command()){
   std::istringstream input(command);std::string kind;input>>kind;
   if(kind=="menu_sound"){
    std::string id;input>>id;
    if(focused && resumed)audio.playMenu(menuSounds,id,audioRandom);
   }
   else if(kind=="music_volume"){
    float value;if(input>>value)audio.music.setVolume(value);
   }
   else if(kind=="effects_volume"){
    float value;if(input>>value)audio.setEffectsVolume(value);
   }
   else if(kind=="general"){
    if(generalOptions.read(input)){if(world){world->equipment().autoReload(generalOptions.autoReload());world->originalHud().options(generalOptions);}}
    else LOG("MENU rejected malformed general settings");
   }
   else if(kind=="video"){
    VideoOptions next;if(next.read(input)&&!(next==videoOptions)){
     videoOptions=next;equipmentScene.equipmentOptions(next);flagScene.equipmentOptions(next);friendlyVisual.options(next);soldierVisual.options(next);if(scene.map){scene.map->options(next);scene.environment.viewDistance=scene.nativeViewDistance*next.distance;}
    }
   }
   else if(kind=="quit")XR(xrRequestExitSession(session));
   else if(kind=="disconnect"){sessionActive=hasPlayer=false;if(world)world->reset();show(Ui::Frontend);nativeMenu.session(false);}
   else if(kind=="cancel_load"&&ui==Ui::Loading){nativeMenu.loading("",0,false,"");show(Ui::Frontend);nativeMenu.session(false);}
   else if(kind=="join"&&(ui==Ui::Loading||ui==Ui::Results)&&world &&
           (!selectedLevel || !installed_maps::Inventory(baseDirectory).available(*selectedLevel))){
    nativeMenu.loading("",0,false,"");sessionActive=hasPlayer=false;selectedLevel=nullptr;
    show(Ui::Frontend);nativeMenu.session(false,"This map is missing or incomplete. Select an installed map or run setup again.");
   }
   else if(kind=="join"&&(ui==Ui::Loading||ui==Ui::Results)&&world){
    nativeMenu.loading("",0,false,"");sessionActive=true;hasPlayer=false;returnUi=Ui::Deployment;lastRoundTime=0;world->beginRound();weaponVisual.clearCountermeasureSprites();show(Ui::Deployment);nativeMenu.session(true);
   }
   else if(kind=="level"){
    std::string map,mode;int size=0;input>>map>>mode>>size;
    auto* chosen=preparedLevel(map);
    if(mode!="gpm_cq" || size!=16)nativeMenu.session(sessionActive,"Choose the 16-player single-player map.");
    else if(!chosen || !installed_maps::Inventory(baseDirectory).available(*chosen))
     nativeMenu.session(sessionActive,"This map is missing or incomplete. Select an installed map or run setup again.");
    else{sessionActive=hasPlayer=false;audio.music.select(chosen->id());show(Ui::Loading);if(chosen!=selectedLevel||!loadFailure.empty())loadLevel(*chosen);sentLoadProgress=-1;std::lock_guard lock(loadMutex);nativeMenu.loading(map,world?1.:std::min(.99,loadProgress),world!=nullptr,loadStage);}
   }
   LOG("MENU command=%s",command.c_str());
  }
  if(auto failure=nativeMenu.error();!failure.empty())throw std::runtime_error("Original menu: "+failure);
  nativeMenu.visible(flashMenuActive()&&focused&&resumed&&headValid);
  menuVisual.prepare(nativeMenu.frame());
  menuCursor={};
  if(vrSettings.active()){
   CleanVR::SlotFrame sample;
   sample.valid=headValid&&world&&sessionActive&&hasPlayer&&ui==Ui::Playing&&!world->inVehicle()&&world->encounter().alive();
   sample.focused=focused&&resumed;sample.tick=inputMillis;sample.origin=slotOrigin;
   if(headValid)sample.head=bf2Pose(head.pose);
   for(int h=0;h<2;++h){
    auto& hand=sample.hands[h];hand.gripValid=handValid[h]&&squeezeActive[h];
    if(hand.gripValid)hand.grip=bf2Pose(handLocal[h]);
    hand.squeeze=h==0?leftSqueeze:rightSqueeze;
   }
   const auto pulse=vrSettings.updateSlots(sample);
   if(pulse.hand>=0)pulseHand(pulse.hand,pulse.strength,pulse.milliseconds,2);
  }
  if(menuActive()&&headValid){
   bool pointerTracked=false;
   auto& pointerPanel=vrSettings.active()?vrPanel:menuPanel;
   if(!pointerPanel.ready())pointerPanel.place({head.pose.position.x,head.pose.position.y,head.pose.position.z},yawOf(head.pose.orientation));
   if(focused&&resumed&&aimValid[1]){
    pointerTracked=true;auto d=rotate(aimLocal[1].orientation,{0,0,-1});auto p=aimLocal[1].position;menuCursor=pointerPanel.intersect({p.x,p.y,p.z},{d.x,d.y,d.z});
   }
   // A missing focus sample is not a trigger release. Re-arm only after the
   // controller is tracked and the physical trigger is actually released.
   bool pointerAvailable=focused&&resumed&&pointerTracked&&triggerAvailable;
   auto event=pointerAvailable&&!vrSettings.active()&&!blockMenuTrigger?menuClick.update(menuCursor.valid,menuCursor.u,menuCursor.v,triggerValue):menuClick.release();
   if(vrSettings.active()){
    vrSettings.input(menuCursor,triggerValue,pointerAvailable,inputMillis);
    if(!vrSettings.active()){recenterRequested=blockMenuTrigger=true;fire=reload=mode=jump=false;}
   }else if(ui==Ui::Portal){
    const auto action=portalHub.pointer(event);
    if(action.kind==refractor::portal::PortalActionKind::OpenVrSettings){
     vrSettings.toggle(world?world->inVehicle():false,world?world->equipment().selectedKit():0,world&&world->encounter().alive(),slotOrigin,inputMillis);
    }else if(action.kind==refractor::portal::PortalActionKind::OpenClassicBf2Menu){
     show(Ui::Frontend);
    }else if(action.kind==refractor::portal::PortalActionKind::LaunchMatch){
     pendingPortalLaunch=action.launch;
     if(action.launch.game==refractor::RefractorGame::BF2){
      if(const auto* found=findPreparedLevel(action.launch.mapFolder)){
       loadLevel(*found);
      }
     }else{
      LOG("PORTAL launching BF2142 standalone map=%s mode=%s/%d team=%d kit=%d heavy=%d",
          action.launch.mapFolder.c_str(),action.launch.mode.c_str(),action.launch.size,
          action.launch.team,action.launch.kitIndex,int(action.launch.heavyArmor));
     }
    }
   }else if(flashMenuActive())nativeMenu.input(event);
   else if(ui==Ui::Deployment&&world&&event.pressed){
    world->originalHud().clickDeployment(event.u*1280,event.v*720);
    if(auto choice=world->originalHud().takeSuicide()){
     if(world->commitSuicide(*choice)){hasPlayer=false;show(world->awaitingSpawn()?Ui::Playing:Ui::Deployment);}
    }else if(auto choice=world->originalHud().takeDeployment()){
     std::string reason;auto before=world->deploymentSerial();
     if(world->deploy(*choice,reason)){
      hasPlayer=world->encounter().alive() && !world->awaitingSpawn();
      show(Ui::Playing);
      if(world->deploymentSerial()!=before)placeAtSpawn();
     }
     else{returnUi=Ui::Deployment;show(Ui::Frontend);nativeMenu.session(true,reason);}
    }
   }
  }else{nativeMenu.input(menuClick.release());if(vrSettings.active())vrSettings.input({},0,false,inputMillis);}
  const bool seatedNow=world&&world->inVehicle();
  const bool wheelUsable=seatedNow&&hasPlayer&&world->encounter().alive()&&headValid&&handValid[0]&&seatButtonAvailable&&
                        focused&&resumed&&state.shouldRender&&!menuActive()&&!overlayWasOpen&&!reset&&
                        !utilityX&&!start&&!gesture.suppressStickActions;
  const auto wheelKey=seatedNow?1+8*world->occupiedVehicleIndex().value()+world->occupiedSeat():0;
  const auto wheelEvent=seatWheel.update(wheelUsable,seatY,wheelKey,slotOrigin,inputMillis,
      bf2Pose(headValid?head.pose:identity()),bf2Pose(handValid[0]?handLocal[0]:identity()));
  if(wheelEvent.haptic)pulseHand(0,wheelEvent.haptic,wheelEvent.ms,2);
  if(wheelEvent.seat>=0&&wheelEvent.seat!=world->occupiedSeat()&&world->selectVehicleSeat(wheelEvent.seat)){
   freeLook={};gunner={};groundSeat={};
   lastVehicleLookSample={};
   for(int h=0;h<2;++h)if(handValid[h])handWorld[h]=worldPose(handLocal[h]);
  }
  const bool changedSeat=previousVehicleSeat!=wheelKey;
  if(changedSeat)vehicleButtons={};
  previousVehicleSeat=wheelKey;
  const bool canDrive=seatedNow&&hasPlayer&&world->encounter().alive()&&focused&&resumed&&headValid&&
                      !menuActive()&&!overlayWasOpen&&!reset&&!wheelEvent.consumed;
  const auto driverIndex=canDrive&&world->occupiedSeat()==0?world->occupiedVehicleIndex():std::nullopt;
  const auto* driven=driverIndex?&world->roundAssets().at(*driverIndex):nullptr;
  GroundDriverWheel wheelGeometry;
  std::array<GroundDriverHand,2> driverHands{};
  const bool hasWheel=driven&&preferences.immersiveDriving&&driven->driver&&!driven->driver->wheelName.empty();
  if(hasWheel){
   const auto& rig=*driven->driver;
   const auto invHull=CleanVR::Inverse(renderHull(*driven));
   wheelGeometry=driverWheelGeometry(rig,driven->steeringWheelDegrees);
   for(int h=0;h<2;++h){
    auto& hand=driverHands[h];
    hand.tracked=handValid[h];
    hand.squeeze=squeezeActive[h]?(h?rightSqueeze:leftSqueeze):NAN;
    hand.trigger=h?(triggerAvailable?triggerValue:NAN):(leftTriggerAvailable?leftTriggerValue:NAN);
    if(hand.tracked)hand.hullPosition=CleanVR::Point(CleanVR::Position(bf2Pose(handWorld[h])),invHull);
   }
  }
  const bool driverModifier=utilityX&&!(hasWheel&&groundDriverInput.ownsWheelGrip(wheelKey,slotOrigin,inputMillis,leftSqueeze,rightSqueeze));
  const auto driving=groundDriverInput.sample(hasWheel?&wheelGeometry:nullptr,driverHands,driven?wheelKey:-1,
      slotOrigin,preferences.drivingPedalMode<.5f,canDrive,driverModifier||gesture.suppressStickActions,
      sticks[0].x,sticks[0].y,rightStickHeld,sprint,inputMillis);
  for(int h=0;h<2;++h)if(driving.grabbed[h])pulseHand(h,.25f,35,2);
  if(canDrive&&(world->freeLookSeat() || gunner.headAim)){
   const auto now=std::chrono::steady_clock::now();
   const double elapsed=lastVehicleLookSample.time_since_epoch().count()?std::chrono::duration<double>(now-lastVehicleLookSample).count():0;
   lastVehicleLookSample=now;
   const bool allowLook=!driverModifier&&!gesture.suppressStickActions;
   if(gunner.headAim)gunner.sample(sticks[1].x,sticks[1].y,preferences.vehicleLookSpeed,elapsed,allowLook);
   else freeLook.sample(sticks[1].x,sticks[1].y,preferences.vehicleLookSpeed,elapsed,allowLook);
   for(int h=0;h<2;++h)if(handValid[h])handWorld[h]=worldPose(handLocal[h]);
  }else{
   lastVehicleLookSample={};
   if(!canDrive){freeLook.armed=false;gunner.center.armed=false;}
  }
  const auto vehicleInput=vehicleButtons.update(canDrive,
      handValid[0]&&squeezeActive[0]&&seatedNow&&!world->personalWeaponSeat()&&!driving.immersive,
      driving.immersive||driverModifier||gesture.suppressStickActions,leftSqueeze,
      rightClickAvailable?std::optional<bool>(rightStickHeld):std::nullopt,inputMillis);
  if(vehicleInput.nextWeapon)world->nextVehicleWeapon();
  const bool canUseVehicle=!driving.immersive&&!(seatedNow&&driverModifier)&&!wheelEvent.consumed&&world&&hasPlayer&&headValid&&handValid[1]&&squeezeActive[1]&&focused&&resumed&&
                           !menuActive()&&!overlayWasOpen&&!gesture.suppressStickActions&&!rightStickHeld&&world->encounter().alive();
  if(!canUseVehicle)vehicleGripArmed=false;
  else if(rightSqueeze<.45f)vehicleGripArmed=true;
  const bool useButtonAvailable=world&&hasPlayer&&headValid&&focused&&resumed&&state.shouldRender&&
      !menuActive()&&!overlayWasOpen&&!reset&&!wheelEvent.consumed&&world->encounter().alive();
  const bool infantryModifier=(preferences.bodySlots&&rightStickHeld)||gesture.rightUtilityHold;
  const bool inventoryActions=!infantryModifier&&!gesture.suppressStickActions;
  const bool gameplayInput=world&&hasPlayer&&world->encounter().alive()&&headValid&&focused&&resumed&&
                           !menuActive()&&!overlayWasOpen&&!reset&&!wheelEvent.consumed;
  if(!gameplayInput||changedSeat)gameplayButtons={};
  if(gameplayInput){
   gameplayButtons.update(leftTriggerAvailable?leftTriggerValue:0.f,triggerValue,rightSqueeze);
   grab=gameplayButtons.rightGrip.down;
   fire=gameplayButtons.rightTrigger.down&&!blockMenuTrigger;
   alternate=gameplayButtons.leftTrigger.down;
  }
  const bool buttonUse=useButtonAvailable&&vehicleUseFromB(reload,seatedNow,driving.immersive,
      world->equipment().armed(),gesture.suppressStickActions||(seatedNow?driverModifier:rightStickHeld));
  const bool vehiclePress=buttonUse||(canUseVehicle&&vehicleGripArmed&&rightSqueeze>.65f);
  if(driving.immersive)reload=false;
  if(vehiclePress)vehicleGripArmed=false;
  bool continuousSlots=false;
  if(gameplayInput && state.shouldRender && preferences.bodySlots && !world->inVehicle() && handValid[1] && squeezeActive[1]){
   const auto& p=head.pose.position;
   bodySlots.placement(preferences.pistolChest,preferences.hipHeight,preferences.slots,preferences.slotRadius);
   continuousSlots=bodySlots.track({p.x,p.y,p.z},yawOf(head.pose.orientation),inputMillis,slotOrigin);
  }else bodySlots.invalidate();
  if(world&&headValid){
   movementHeading.update(yawOf(worldPose(head.pose).orientation),dt,reset);
   if(!menuActive()&&focused&&resumed&&(handValid[1]||buttonUse)&&world->encounter().alive()){
    auto& items=world->equipment();const auto hand=handLocal[1].position;
    int hover=bodySlots.available()?bodySlots.hover({hand.x,hand.y,hand.z},items):-1;
    const bool wasArmed=items.armed();
    const int previousSlot=items.selectedSlot();
    float exitHeading=0;
    const bool usedVehicle=vehiclePress && (buttonUse||world->inVehicle()||!preferences.bodySlots||hover<0) &&
                           world->useVehicle(exitHeading);
    if(usedVehicle){
     ++slotOrigin;handheldShots={};heldVisual.resetTracking();lastSlotHover=-1;audio.stopHeld();
     if(world->inVehicle())alignTracking(openXrPose(seatedReference.pose),0.f);
     else alignTracking(head.pose,exitHeading);
     const auto feet=world->renderedFeet();navX=feet.x;navY=feet.y;navZ=feet.z;
     for(int h=0;h<2;++h)if(handValid[h])handWorld[h]=worldPose(handLocal[h]);
     blockMenuTrigger=true;fire=reload=mode=false;
    }
    const bool classic=!preferences.bodySlots && !world->inVehicle() && !usedVehicle;
    const int cycle=equipmentCycle.update(sticks[1].x,sticks[1].y,mode,classic,gesture.rightUtilityHold,gesture.suppressStickActions);
    if(!world->inVehicle()&&!usedVehicle){
     if(bodySlots.available()&&inventoryActions&&hover>=0&&(!continuousSlots||hover!=lastSlotHover)&&!grab)
      pulseHand(1,.15f,30,2);
     lastSlotHover=preferences.bodySlots?hover:-1;
     if(continuousSlots&&inventoryActions&&grab&&!grabWasHeld&&hover>=0){
      if(items.armed()&&items.selectedSlot()==hover)items.stow();
      else if(items.equip(hover))pulseHand(1,.65f,85,2);
     }
     if(classic && !items.armed())items.equip(items.selectedSlot());
     if(cycle)items.cycle(cycle);
     if(wasArmed!=items.armed() || previousSlot!=items.selectedSlot()){
      weaponVisual.clearHeldFlash();
      manualReload.cancel();
      heldVisual.reset();
      audio.stopHeld();
      if(items.armed())audio.playHeld(items.weapon().definition.sounds[int(WeaponSound::Deploy)]);
     }
     if(preferences.bodySlots && mode && items.armed() && items.weapon().cycleFireMode())
      audio.playHeld(items.weapon().definition.sounds[int(WeaponSound::SwitchFireRate)]);
    }
    grabWasHeld=grab;
   }else{grabWasHeld=true;equipmentCycle.reset();lastSlotHover=-1;}
  }else equipmentCycle.reset();
  auto playAt=[&](const PcmClip& clip,obf2::Vec3f position,const XrPosef& listener,unsigned handlingSource=0,float volume=1,float pitch=1){
   auto source=world->toRender(position);
   obf2::Vec3f delta{source.x-listener.position.x,source.y-listener.position.y,source.z-listener.position.z};
   float distance=obf2::length(delta);
   auto right=rotate(listener.orientation,{1,0,0});
   float pan=clip.spatial && distance>0.f?obf2::dot(delta,{right.x,right.y,right.z})/distance:0.f;
   audio.play(clip,volume*clip.gainAt(distance),pan,world->soundPropagation().delayTicks(clip,distance),handlingSource,pitch);
  };
  auto playBank=[&](const SoldierVoiceBank& bank,obf2::Vec3f point,const XrPosef& listener){
   auto index=std::uniform_int_distribution<size_t>(0,bank.clips.size()-1)(audioRandom);
   playAt(bank.clips[index],point+bank.offset,listener);
  };
  auto playImpacts=[&](const std::vector<MaterialImpact>& contacts,const XrPosef& listener){
   for(const auto& contact:contacts)
    if(const auto* bank=world->impactSound(contact))playBank(*bank,contact.point,listener);
  };
  std::uintptr_t trackedWeapon=0;
  const auto firingOrigin=slotOrigin;
  bool firearmLaunched=false;
  const bool canUsePersonalWeapon=world&&(!world->inVehicle()||world->personalWeaponSeat());
  if(canUsePersonalWeapon&&focused&&resumed&&headValid&&handValid[1]&&aimValid[1]&&!menuActive()){
   const auto& hand=handWorld[1];const auto aim=worldPose(aimLocal[1]);
   const bool leftTracked=handValid[0]&&aimValid[0];
   const auto leftAim=leftTracked?worldPose(aimLocal[0]):identity();
   auto& equipped=world->equipment().weapon();
   manualReload.beginFrame(equipped,slotOrigin,state.predictedDisplayTime,
       preferences.manualReload&&inventoryActions&&world->equipment().armed()&&world->encounter().alive(),
       preferences.magazineGuide,alternate,reload);
   const bool manualOwns=manualReload.ownsReload();
   if(!leftTriggerAvailable||!leftTracked)manualReload.cancel();
   auto trackHands=[&](){
    const auto rig=heldVisual.rigWorldAt(worldPose(referencePose));
    return heldVisual.track(worldPose(head.pose),hand,aim,leftTracked?&handWorld[0]:nullptr,leftSqueeze,world->weapon(),world->equipment().armed(),preferences,state.predictedDisplayTime,&manualReload,leftTracked?&leftAim:nullptr,&rig);
   };
   heldVisual.update(dt,world->weapon(),{});
   if(!trackHands())manualReload.cancel();
   int priorAmmo=0,priorReserves=0;
   const bool inventoryAccepted=!manualReload.takeRefill(priorAmmo,priorReserves)||
       equipped.manualRefill(false,priorAmmo,priorReserves);
   const auto reloadFeedback=manualReload.takeFeedback();
   if(inventoryAccepted){
    if(reloadFeedback.cue!=QuestManualReload::Cue::None){
     auto sndIt=magazineSounds.find(equipped.definition.name);
     if(sndIt==magazineSounds.end()&&!magazineSounds.empty())sndIt=magazineSounds.begin();
     if(sndIt!=magazineSounds.end())
      audio.playHeld(sndIt->second[reloadFeedback.cue==QuestManualReload::Cue::Insert?1:0]);
    }
    if(reloadFeedback.milliseconds)pulseHand(0,reloadFeedback.strength,reloadFeedback.milliseconds,2);
   }
   const auto source=heldVisual.muzzleOffset(world->weapon().definition);
   auto offset=rotate(hand.orientation,source);const auto kind=world->weapon().definition.kind;
   bool aimed=kind==ItemKind::Gun||kind==ItemKind::Rocket||kind==ItemKind::Launcher;
   if(aimed&&world->equipment().armed())trackedWeapon=reinterpret_cast<std::uintptr_t>(&world->weapon());
   auto forward=aimed?rotate(hand.orientation,heldVisual.forward(world->weapon().definition)):rotate(aim.orientation,{0,0,-1});
   const auto effectPoint=obf2::transformPoint(heldVisual.itemWorld(hand),equipped.definition.muzzleLight.itemPosition);
   const WorldPoint lightPosition{effectPoint.x,effectPoint.y,effectPoint.z};
   auto result=world->advanceWeapon(dt,fire&&inventoryActions,reload,{hand.position.x,hand.position.y,hand.position.z},
      {hand.position.x+offset.x,hand.position.y+offset.y,hand.position.z+offset.z},{forward.x,forward.y,forward.z},
      manualOwns,manualReload.blocksFire(),&lightPosition);
   if(result.shot||result.reloadStarted||result.reloadFinished){heldVisual.update(0,world->weapon(),result);trackHands();}
   firearmLaunched=result.gunProjectileCreated;
   if(result.shot){
    weaponVisual.startHeldFlash(equipped.definition,state.predictedDisplayTime);
    weaponVisual.startHeldSprites(equipped.definition,heldVisual.itemWorld(hand),state.predictedDisplayTime,videoOptions.effects);
    audio.playHeld(world->weapon().definition.sounds[int(WeaponSound::Fire)]);
    if(preferences.fireHaptics&&firearmLaunched){
     auto pulses=handheldFeedback(handheldShots,reinterpret_cast<std::uintptr_t>(&world->weapon()),inputMillis,heldVisual.supporting(),preferences.hapticPercent);
     for(int h=0;h<2;++h)if(handValid[h])pulseHand(h,pulses[h].strength,pulses[h].ms,0);
    }
   }
   if(result.empty)audio.playHeld(world->weapon().definition.sounds[int(WeaponSound::Empty)]);
   if(result.reloadStarted)audio.playHeld(world->weapon().definition.sounds[int(WeaponSound::Reload)]);
   playImpacts(result.impacts,worldPose(head.pose));
  }else if(world&&world->inVehicle()&&focused&&resumed&&headValid&&!menuActive()){
   manualReload.cancel();
   heldVisual.reset();
   const auto aimPose=worldPose(head.pose);
   const auto aimFwd=rotate(aimPose.orientation,{0,0,-1});
   if(world->fireVehicleWeapon(fire&&!gesture.suppressStickActions,
        {aimPose.position.x,aimPose.position.y,aimPose.position.z},{aimFwd.x,aimFwd.y,aimFwd.z})){
    if(preferences.fireHaptics){for(int h=0;h<2;++h)if(handValid[h])pulseHand(h,.65f,45,0);}
   }
   auto frame=world->advanceWeapon(dt,false,false,{},{},{});
   playImpacts(frame.impacts,worldPose(head.pose));
  }else if(world){manualReload.cancel();heldVisual.reset();world->pauseWeapon();if(audioFocused&&ui!=Ui::Deployment){audio.silence();audioFocused=false;}}
  if(world && sessionActive && focused && resumed && headValid && (ui==Ui::Playing||ui==Ui::Deployment)){
   world->advanceCountermeasures(dt,vehicleInput.countermeasure);
   audio.recoverIfDisconnected();
   auto before=world->deploymentSerial();
   float roundElapsed=lastRoundTime?float(std::clamp((state.predictedDisplayTime-lastRoundTime)*1e-9,0.,0.1)):0.f;
   lastRoundTime=state.predictedDisplayTime;
   const bool sameDriver=ui==Ui::Playing&&driverIndex&&world->occupiedSeat()==0&&driverIndex==world->occupiedVehicleIndex();
   const auto listenerPose=worldPose(head.pose);
   if(canDrive && state.shouldRender && world->occupiedSeat()>0 && gunner.key && !driverModifier && !gesture.suppressStickActions){
    const auto native=driverPoseMatrix(world->vehicleCamera());
    const auto body=driverPoseMatrix(world->roundAssets().at(*world->occupiedVehicleIndex()).transform());
    world->sampleGunnerCamera(roundElapsed,gunner.cameraMouse(native,bf2Pose(listenerPose),body,sticks[1].x,sticks[1].y,preferences.turnSpeed));
   }else world->sampleGunnerCamera(0,{});
   const auto listener=world->toGame({listenerPose.position.x,listenerPose.position.y,listenerPose.position.z});
   const auto earRight=rotate(listenerPose.orientation,{1,0,0});
   const auto axis=[](float value){return value>.25f?1.f:value<-.25f?-1.f:0.f;};
   // Parked and coasting aircraft share the round's clock while the deployment map is open.
   const AircraftStickFrame pilotStick{sticks[1].x,sticks[1].y,preferences.flightStickSpeed,sprint,driverModifier};
   const bool pilotFrame=sameDriver && state.shouldRender && roundElapsed>0;
   const bool acceptPilotInput=pilotFrame && !gesture.suppressStickActions;
   audio.jets.sync(world->roundAssets());
   auto aircraftTick=[&](const AircraftSoundTick& tick){
    const obf2::Vec3f listenerRight{earRight.x,earRight.y,-earRight.z};
    const auto velocity=world->audioListenerVelocity();
    if(tick.bladeRadians)audio.helicopters.tick(tick,listener,listenerRight,velocity);
    else audio.jets.tick(tick,listener,listenerRight,velocity);
   };
   world->advanceAircraftDrive(roundElapsed,sticks[0].y,!acceptPilotInput,
                               {axis(sticks[0].x),0.f,0.f},pilotFrame?&pilotStick:nullptr,
                               [](void* ctx,const AircraftSoundTick& tick){(*static_cast<decltype(aircraftTick)*>(ctx))(tick);},&aircraftTick);
   weaponVisual.updateCountermeasureSprites(world->countermeasurePoses(),world->countermeasureTimeNs(),videoOptions.effects,world->jetBoostSprites());
   audio.helicopters.advance(roundElapsed,world->roundAssets(),
       world->occupiedSeat()==0 && world->encounter().alive()?world->occupiedVehicleIndex():std::nullopt,
       acceptPilotInput?axis(sticks[0].y):0.f,acceptPilotInput?axis(sticks[0].x):0.f,
       listener,{earRight.x,earRight.y,-earRight.z},world->audioListenerVelocity());
   auto carTick=[&](const GroundDriveAudioTick& tick) {
    if(auto sound=world->carSoundPose(tick.assetIndex))
     audio.cars.tick(*sound,tick,listener,{earRight.x,earRight.y,-earRight.z},audioRandom,world->audioListenerVelocity());
   };
   world->advanceGroundDrive(roundElapsed,driving.steer,driving.throttle,!sameDriver||driverModifier||gesture.suppressStickActions,
                             [](void* context,const GroundDriveAudioTick& tick){(*static_cast<decltype(carTick)*>(context))(tick);},&carTick,GroundDriveSources::All);
   auto player=worldPose(head.pose);auto encounterFrame=world->advanceEncounter(roundElapsed,{player.position.x,player.position.y,player.position.z},-movementHeading.yaw());
   bool hurt=encounterFrame.playerHit;
   for(const auto& shot:encounterFrame.shots)hurt|=shot.damaged;
   if(ui==Ui::Playing)for(const auto& cue:encounterFrame.weaponCues)
    playAt(world->botWeaponSound(cue),cue.position,player,cue.handlingSource);
   if(hurt&&handValid[0])pulseHand(0,.35f,80,1);
   if(encounterFrame.died||encounterFrame.waveStarted)audio.silence();
   if(ui==Ui::Playing)playImpacts(encounterFrame.impacts,player);
   if(encounterFrame.died || encounterFrame.revived){
    hasPlayer=world->encounter().alive();
    show(hasPlayer?Ui::Playing:Ui::Deployment);
   }
   if(ui==Ui::Playing && !world->encounter().alive() && !world->awaitingSpawn() && !world->round().winner())
    show(Ui::Deployment);
   if(before!=world->deploymentSerial()){
    hasPlayer=world->encounter().alive();show(hasPlayer?Ui::Playing:Ui::Deployment);placeAtSpawn();
   }
   for(const auto& event:world->takeBotFootsteps()){
    const auto& cue=event.sound;
    playAt(*cue.clip,cue.position,player,0,cue.volume,cue.pitch);
   }
   for(const auto& cue:world->takePlayerFootsteps())playAt(*cue.clip,cue.position,player,0,cue.volume,cue.pitch);
   for(const auto& event:encounterFrame.voices)playBank(world->soldierVoice(event),event.feet,player);
   soldierVisual.animate(dt,world->encounter());friendlyVisual.animate(dt,world->encounter());
   if(int winner=world->round().winner()){
    sessionActive=hasPlayer=false;show(Ui::Results);nativeMenu.session(false);
    nativeMenu.loading(selectedLevel->id(),1,true,"",winner,world->round().tickets(1),world->round().tickets(2),world->encounter().scores().menuData());
   }
   audioFocused=true;
  }else lastRoundTime=0;
  if(world&&sessionActive&&focused&&resumed&&headValid&&ui==Ui::Playing&&!menuActive()&&
     !overlayWasOpen&&!reset&&world->encounter().alive()){
   const auto occupied=world->occupiedVehicleIndex();
   const int seat=world->occupiedSeat();
   const bool sameSeat=occupied&&wheelKey==1+8*(*occupied)+seat;
   const auto* vehicle=sameSeat?&world->roundAssets().at(*occupied):nullptr;
   audio.horn.drive(world->vehicleHorns(),vehicle,seat,driverModifier||gesture.suppressStickActions||wheelEvent.consumed,
                    handValid[1]&&aimValid[1],triggerAvailable?triggerValue:NAN,driving,
                    preferences.drivingPedalMode<.5f,inputMillis);
  }else audio.horn.mute();
  if(world&&sessionActive&&focused&&resumed&&headValid&&(ui==Ui::Playing||ui==Ui::Deployment)){
   const auto listener=worldPose(head.pose);
   const auto p=listener.position,right=rotate(listener.orientation,{1,0,0});
   audio.listener(world->toGame({p.x,p.y,p.z}),{right.x,right.y,-right.z});
   const auto velocity=world->occupiedVehicleVelocity();
   audio.cockpit(world->roundAssets(),world->occupiedVehicleIndex(),world->occupiedSeat(),
                 velocity?std::optional<float>{obf2::length(*velocity)}:std::nullopt);
  }else audio.muteAmbience();
  if(world&&headValid&&!flashMenuActive()){auto player=worldPose(head.pose);world->updateHud(dt,{player.position.x,player.position.y,player.position.z},-yawOf(player.orientation)*57.2957795f);if(ui==Ui::Deployment)world->originalHud().showDeployment(hasPlayer&&world->encounter().alive());originalHudVisual.prepare(world->originalHud());}
  std::array<XrView,2>views{{{XR_TYPE_VIEW},{XR_TYPE_VIEW}}};XrViewState viewState{XR_TYPE_VIEW_STATE};uint32_t count=0;
  XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};li.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;li.displayTime=state.predictedDisplayTime;li.space=local;XR(xrLocateViews(session,&li,&viewState,2,&count,views.data()));
  const auto viewFlags=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
  bool render=state.shouldRender&&trackingReady&&count==2&&(viewState.viewStateFlags&viewFlags)==viewFlags;
  const bool firingView=render&&sessionActive&&hasPlayer&&world&&world->encounter().alive()&&
                        !menuActive()&&preferences.firingCameraShake&&slotOrigin==firingOrigin;
  const auto cameraKick=firingCamera.sample(firingView?trackedWeapon:0,slotOrigin,inputMillis,firearmLaunched,preferences.firingCameraStrength);
  const bool lockGunnerEye=headValid&&world&&preferences.gunnerPositionLock&&world->aimedVehicleSeat();
  const auto trackedHead=headValid?worldPose(gunnerEyePose(head.pose,head.pose.position,calibration,lockGunnerEye)):identity();
  std::array<XrCompositionLayerProjectionView,2>projectionViews{{{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}}};
  if(render&&sessionActive&&!flashMenuActive())effectsTime+=dt;
  if(world&&sessionActive&&handValid[1]&&!menuActive()&&world->encounter().alive()&&!world->inVehicle()&&world->equipment().armed()){
   const auto itemFrame=heldVisual.itemWorld(handWorld[1]);
   weaponVisual.updateHeldSprites(&itemFrame,state.predictedDisplayTime);
  }else weaponVisual.updateHeldSprites(nullptr,state.predictedDisplayTime);
  if(scene.map){
   if(scene.selectWeather(vrSettings.weatherVisibility())){
    flagScene.environment=scene.environment;
    friendlyVisual.setEnvironment(scene.environment);soldierVisual.setEnvironment(scene.environment);
   }
   scene.map->clearShadows();
   if(world)scene.map->setMuzzleLights(world->muzzleLights(),worldPose(head.pose).position);
   if(render&&world&&sessionActive&&!flashMenuActive()&&scene.map->needsShadows()){
    auto lightView=scene.map->beginShadows(worldPose(head.pose).position);
    friendlyVisual.draw(lightView,*world);soldierVisual.draw(lightView,*world);scene.map->finishShadows();
   }
  }
  if(render && scene.map){
   if(world)scene.map->syncRoundAssets(world->roundAssets(),world->assetRevision(),world->occupiedVehicleIndex(),&world->rotorFrames(),world->occupiedSeat());
   scene.map->setAnimationTime(effectsTime);
  }
  if(ui==Ui::Portal){
   portalTheme=portalHub.stepTheme(dt);
   const auto& px=portalHub.renderCanvas();
   portalVisual.uploadCanvas(px,refractor::portal::PortalHub::kWidth,refractor::portal::PortalHub::kHeight,portalHub.canvasSerial());
  }
  if(render)for(int e=0;e<2;e++){
   Eye& eye=eyes[e];uint32_t index=0;XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};XR(xrAcquireSwapchainImage(eye.swap,&ai,&index));
   XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wait.timeout=XR_INFINITE_DURATION;XR(xrWaitSwapchainImage(eye.swap,&wait));
   eye.target.begin(eye.images.at(index).image,videoOptions.aa);
   glViewport(0,0,eye.w,eye.h);glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);
   if(ui==Ui::Portal)glClearColor(portalTheme.skyHorizon[0],portalTheme.skyHorizon[1],portalTheme.skyHorizon[2],1);
   else glClearColor(scene.environment.color[0],scene.environment.color[1],scene.environment.color[2],1);
   glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
   const auto trackedEye=worldPose(gunnerEyePose(views[e].pose,head.pose.position,calibration,lockGunnerEye));
   XrVector3f one{1,1,1};XrMatrix4x4f projection;
   XrMatrix4x4f_CreateProjectionFov(&projection,GRAPHICS_OPENGL_ES,views[e].fov,.05f,scene.environment.viewDistance);
   const auto camera=firingEyeView(trackedEye,trackedHead,projection,cameraKick);
   const auto& vp=camera.scene;const auto& worldEye=camera.eye;
   if(ui==Ui::Portal){
    XrMatrix4x4f localModel,localView,localVP;XrMatrix4x4f_CreateTranslationRotationScale(&localModel,&views[e].pose.position,&views[e].pose.orientation,&one);XrMatrix4x4f_InvertRigidBody(&localView,&localModel);XrMatrix4x4f_Multiply(&localVP,&projection,&localView);
    portalVisual.draw(localVP,portalTheme,effectsTime,menuPanel,vrSettings.active()?MenuHit{}:menuCursor);
    eye.target.resolve();glFlush();XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};XR(xrReleaseSwapchainImage(eye.swap,&release));
    auto& p=projectionViews[e];p.pose=views[e].pose;p.fov=views[e].fov;p.subImage.swapchain=eye.swap;p.subImage.imageRect={{0,0},{(int32_t)eye.w,(int32_t)eye.h}};p.subImage.imageArrayIndex=0;
    continue;
   }
   if(scene.map)scene.drawMap(vp,worldEye.position,true,world?&world->jetSurfacePoses():nullptr);
   if(scene.map)scene.map->drawGrowth(vp,worldEye.position,scene.environment);
   if(world&&!menuActive()&&world->encounter().alive()&&!world->inVehicle()){
    auto& items=world->equipment();if(handValid[1]){
     heldVisual.draw(vp,handWorld[1],items.selectedKit(),equipmentScene,true,items.armed());
     if(items.armed())weaponVisual.drawHeldFlash(vp,heldVisual.itemWorld(handWorld[1]),state.predictedDisplayTime);
    }
   }
   const auto* slotPreview=vrSettings.preview();
   if(world&&world->encounter().alive()&&(slotPreview||(!menuActive()&&!world->inVehicle()&&bodySlots.available()))){
    auto& items=world->equipment();
    for(int slot=0;slot<7;slot++)if(auto* item=items.inSlot(slot);item&&(slotPreview||!items.armed()||slot!=items.selectedSlot())){
     const auto anchor=slotPreview?slotPreview->anchors[slot]:bodySlots.nativeAnchor(slot);
     const auto pose=worldPose(openXrPose(VrSlotLayout::gear(slot,slotPreview?slotPreview->chest:preferences.pistolChest,anchor)));
     equipmentScene.draw(vp,&pose,nullptr,true,false,item->definition.model,item->definition.supplyBag());
    }
   }
   if(world && !flashMenuActive()){
    for(const auto& bag:world->supplyBags()){
     auto at=world->toRender(bag.position);
     equipmentScene.drawSupplyBag(vp,{at.x,at.y,at.z},bag.yaw,bag.model,bag.resting);
    }
   }
   if(world){if(world->round().running())flagScene.drawFlags(vp,*world);friendlyVisual.draw(vp,*world);soldierVisual.draw(vp,*world);weaponVisual.draw(vp,nullptr,world->weapon(),world->shotVisuals(),*world);if(scene.map&&!flashMenuActive())scene.map->drawEffects(vp,worldEye,effectsTime,scene.environment);}
   if(world&&ui==Ui::Playing)weaponVisual.drawHeldSprites(vp,worldEye,scene.environment,videoOptions.effects);
   if(world&&ui==Ui::Playing)weaponVisual.drawCountermeasureSprites(vp,worldEye,scene.environment,videoOptions.effects,scene.map.get());
   if(world&&headValid&&ui==Ui::Playing)originalHudVisual.draw(camera.hud,trackedHead,preferences.hudDepth,preferences.hudScale);
   if(menuActive()){
    if(slotPreview){
     const auto marker=worldPose(openXrPose(slotPreview->anchors[slotPreview->selected]));
     originalHudVisual.drawSlotMarker(vp,projection,marker.position,eye.w,eye.h);
    }
    XrMatrix4x4f localModel,localView,localVP;XrMatrix4x4f_CreateTranslationRotationScale(&localModel,&views[e].pose.position,&views[e].pose.orientation,&one);XrMatrix4x4f_InvertRigidBody(&localView,&localModel);XrMatrix4x4f_Multiply(&localVP,&projection,&localView);
    if(ui!=Ui::Playing){
     if(ui==Ui::Deployment&&world)originalHudVisual.drawPanel(localVP,menuPanel);
     menuVisual.draw(localVP,menuPanel,vrSettings.active()?MenuHit{}:menuCursor,ui==Ui::Deployment);
    }
   }
   eye.target.resolve();glFlush();XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};XR(xrReleaseSwapchainImage(eye.swap,&release));
   auto& p=projectionViews[e];p.pose=views[e].pose;p.fov=views[e].fov;p.subImage.swapchain=eye.swap;p.subImage.imageRect={{0,0},{(int32_t)eye.w,(int32_t)eye.h}};p.subImage.imageArrayIndex=0;
  }
  XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};layer.space=local;layer.viewCount=2;layer.views=projectionViews.data();
  const XrCompositionLayerBaseHeader* layers[2]={reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer),nullptr};
  unsigned layerCount=render?1:0;
  XrCompositionLayerQuad overlay{XR_TYPE_COMPOSITION_LAYER_QUAD};
  if(render&&focused&&resumed&&headValid&&seatWheel.active&&!menuActive()&&world&&world->inVehicle()&&world->encounter().alive()){
   if(seatWheel.draw(inputMillis,vrPixels)){uploadVrSettings(512,512);seatWheel.presented(inputMillis);}
   overlay.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT|XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
   overlay.space=local;overlay.eyeVisibility=XR_EYE_VISIBILITY_BOTH;overlay.pose=openXrPose(seatWheel.panel);
   overlay.size={.32f,.32f};overlay.subImage.swapchain=vrSwap;overlay.subImage.imageRect={{0,0},{512,512}};
   layers[layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&overlay);
  }else if(render&&focused&&resumed&&headValid&&vrSettings.active()&&vrPanel.ready()){
   if(vrSettings.render(inputMillis,vrPixels))uploadVrSettings();
   if(vrImageReady){
    overlay.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT|XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
    overlay.space=local;overlay.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
    overlay.pose={yawQuat(vrPanel.yaw),{vrPanel.center.x,vrPanel.center.y,vrPanel.center.z}};
    overlay.size={vrPanel.width(),vrPanel.width()/vrPanel.aspect};
    overlay.subImage.swapchain=vrSwap;overlay.subImage.imageRect={{0,0},{1024,800}};
    layers[layerCount++]=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&overlay);
   }
  }
  XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};end.displayTime=state.predictedDisplayTime;end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;end.layerCount=layerCount;end.layers=layerCount?layers:nullptr;XR(xrEndFrame(session,&end));
  frames++;auto now=std::chrono::steady_clock::now();float elapsed=std::chrono::duration<float>(now-logTime).count();if(elapsed>=5){LOG("FRAME appFPS=%.1f render=%d focused=%d head=%d hands=%d,%d nav=%.1f,%.1f GL=0x%x",frames/elapsed,render,focused,headValid,handValid[0],handValid[1],navX,navZ,glGetError());if(world)world->logState();frames=0;logTime=now;}
 }
 void uploadVrSettings(unsigned width=1024,unsigned height=800){
  const unsigned pitch=width*4;
  if(!vrSwap){
   XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};info.usageFlags=XR_SWAPCHAIN_USAGE_SAMPLED_BIT|XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
   info.format=vrFormat;info.width=1024;info.height=800;info.arraySize=info.faceCount=info.mipCount=info.sampleCount=1;
   XR(xrCreateSwapchain(session,&info,&vrSwap));uint32_t n=0;XR(xrEnumerateSwapchainImages(vrSwap,0,&n,nullptr));
   vrImages.resize(n,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
   XR(xrEnumerateSwapchainImages(vrSwap,n,&n,reinterpret_cast<XrSwapchainImageBaseHeader*>(vrImages.data())));
  }
  vrUpload.resize(height*pitch);
  // GDI text starts in the top row. GLES swapchain images start in the bottom row.
  for(unsigned y=0;y<height;++y)std::memcpy(vrUpload.data()+y*pitch,vrPixels.data()+(height-1-y)*pitch,pitch);
  XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};uint32_t index=0;XR(xrAcquireSwapchainImage(vrSwap,&acquire,&index));
  XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wait.timeout=XR_INFINITE_DURATION;XR(xrWaitSwapchainImage(vrSwap,&wait));
  glBindTexture(GL_TEXTURE_2D,vrImages[index].image);glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,vrUpload.data());glFlush();
  XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};XR(xrReleaseSwapchainImage(vrSwap,&release));vrImageReady=true;
 }
 void destroy(){
  if(vrSwap)xrDestroySwapchain(vrSwap);
  nativeMenu.stop();audio.stop();
  if(context!=EGL_NO_CONTEXT){menuVisual.destroy();soldierVisual.destroy();friendlyVisual.destroy();soldierLightmap.destroy();flagScene.destroy();originalHudVisual.destroy();heldVisual.destroy();weaponVisual.destroy();scene.destroy();equipmentScene.destroy();}
  for(auto& eye:eyes){if(context!=EGL_NO_CONTEXT){eye.target.destroy();}if(eye.swap)xrDestroySwapchain(eye.swap);}
  for(auto space:aimSpaces)if(space)xrDestroySpace(space);
  for(auto space:grips)if(space)xrDestroySpace(space);if(viewSpace)xrDestroySpace(viewSpace);if(local)xrDestroySpace(local);
  if(session)xrDestroySession(session);if(actionSet)xrDestroyActionSet(actionSet);if(instance)xrDestroyInstance(instance);
  if(display!=EGL_NO_DISPLAY){eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(context!=EGL_NO_CONTEXT)eglDestroyContext(display,context);if(surface!=EGL_NO_SURFACE)eglDestroySurface(display,surface);eglTerminate(display);}
 }
};
static void appCommand(android_app* android,int32_t cmd){auto* app=(App*)android->userData;if(cmd==APP_CMD_RESUME)app->resumed=true;else if(cmd==APP_CMD_PAUSE){app->resumed=false;app->audio.suspend();}else if(cmd==APP_CMD_DESTROY)app->exit=true;}
static int32_t appKey(android_app* android,AInputEvent* event){
 auto& app=*static_cast<App*>(android->userData);
 if(!app.world || !app.sessionActive || !app.resumed || !app.focused || app.menuActive() ||
    !app.world->encounter().alive() || AInputEvent_getType(event)!=AINPUT_EVENT_TYPE_KEY ||
    AKeyEvent_getAction(event)!=AKEY_EVENT_ACTION_DOWN || AKeyEvent_getRepeatCount(event)!=0)return 0;
 const int code=AKeyEvent_getKeyCode(event);
 if(code<AKEYCODE_A || code>AKEYCODE_Z)return 0;
 char key[]="IDKey_A";
 key[6]=static_cast<char>('A'+code-AKEYCODE_A);
 return app.world->originalHud().pressMapKey(key) ? 1 : 0;
}
extern "C" void android_main(android_app* android){
 JNIEnv* env=nullptr;android->activity->vm->AttachCurrentThread(&env,nullptr);App app(android);android->userData=&app;android->onAppCmd=appCommand;
 android->onInputEvent=appKey;
 try{
  bool initialized=false;
  while(!android->destroyRequested&&!app.exit){
   android_poll_source* source=nullptr;int events=0;int timeout=app.running?0:50;
   while(ALooper_pollOnce(timeout,nullptr,&events,(void**)&source)>=0){if(source)source->process(android,source);timeout=0;if(android->destroyRequested||app.exit)break;}
   if(android->destroyRequested||app.exit)break;
   if(!initialized&&app.resumed&&android->window){app.initialize();initialized=true;}
   if(initialized){app.events();if(app.running)app.frame();}
  }
 }catch(const std::exception& e){LOG("FATAL: %s",e.what());ANativeActivity_finish(android->activity);}
 app.destroy();android->activity->vm->DetachCurrentThread();LOG("Stopped");
}
