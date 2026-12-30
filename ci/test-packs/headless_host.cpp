// Headless check: real miRack engine/app/plugin code, drawing and window stubbed.
#include "rack.hpp"
#include "window.hpp"
#include "asset.hpp"
#include <dlfcn.h>
#include <signal.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <math.h>
#include <unistd.h>
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#ifndef STEPS
#define STEPS 44100
#endif
using namespace rack;
namespace rack {
GLFWwindow*gWindow=NULL; NVGcontext*gVg=NULL; std::shared_ptr<Font> gGuiFont; float gPixelRatio=1,gWindowRatio=1; bool gAllowCursorLock=true; int gGuiFrame=0; Vec gMousePos; bool gForceRMB=false;
std::list<Plugin*> gPlugins; std::string gToken; Plugin::~Plugin(){} void Plugin::addModel(Model*m){m->plugin=this;models.push_back(m);}
SVG::SVG(const std::string&f){ NSVGimage*i=nsvgParseFromFile(f.c_str(),"px",SVG_DPI); image=1; if(!i||i->width==0){printf("    missing svg %s\n",f.c_str());size=Vec(20,20);} else size=Vec(i->width,i->height); if(i)nsvgDelete(i);}
SVG::~SVG(){} std::shared_ptr<SVG> SVG::load(const std::string&f){return std::make_shared<SVG>(f);}
Font::Font(const std::string&){handle=0;} Font::~Font(){} std::shared_ptr<Font> Font::load(const std::string&f){return std::make_shared<Font>(f);}
}
extern "C" { static BNDtheme theTheme; const BNDtheme*bndGetTheme(void){return &theTheme;} }
static bool has(Plugin*p,const char*s){for(auto*m:p->models)if(m->slug==s)return true;return false;}
static Model*get(Plugin*p,const char*s){for(auto*m:p->models)if(m->slug==s)return m;printf("no %s\n",s);exit(1);}
static const char*stage="start"; static std::string cur;
static void where(const char*n,void*a){ Dl_info i; if(dladdr(a,&i)&&i.dli_fname) printf("    %s %s+0x%lx %s\n",n,i.dli_fname,(unsigned long)((char*)a-(char*)i.dli_fbase),i.dli_sname?i.dli_sname:"?"); else printf("    %s %p\n",n,a); }
static void crash(int sig,siginfo_t*si,void*u){ printf("  CRASH in %s, %s: signal %d, address %p\n",cur.c_str(),stage,sig,si->si_addr);
#ifdef __arm__
 auto&m=((ucontext_t*)u)->uc_mcontext; where("at",(void*)m.arm_pc); where("from",(void*)m.arm_lr);
#elif defined __x86_64__
 where("at",(void*)((ucontext_t*)u)->uc_mcontext.gregs[REG_RIP]);
#endif
 _exit(128+sig); }
int main(int c,char**v){
 struct sigaction sa; memset(&sa,0,sizeof sa); sa.sa_sigaction=crash; sa.sa_flags=SA_SIGINFO; for(int q:{SIGSEGV,SIGBUS,SIGILL,SIGFPE,SIGABRT}) sigaction(q,&sa,NULL);
 setbuf(stdout,NULL); assetInit(); engineInit(); engineSetSampleRate(44100); gRackWidget=new RackWidget;
 std::vector<Plugin*> ps;
 for(int i=1;i<c;i++){ std::string d=v[i]; void*h=dlopen((d+"/plugin.so").c_str(),RTLD_NOW); if(!h){printf("%s: %s\n",v[i],dlerror());return 1;}
  auto f=(void(*)(Plugin*))dlsym(h,"init"); auto*p=new Plugin; p->path=d; p->handle=h; f(p); ps.push_back(p);
  int ok=0,bad=0; for(auto*m:p->models){ cur=m->slug; stage="opening"; if(getenv("VERBOSE"))printf("  %s\n",m->slug.c_str()); fflush(stdout); pid_t kid=fork(); if(kid){ int st=0; waitpid(kid,&st,0); if(st==0)ok++; else {bad++; if(WIFSIGNALED(st))printf("  HANGS or dies: %s, signal %d\n",m->slug.c_str(),WTERMSIG(st));} continue; }
   signal(SIGALRM,SIG_DFL); alarm(120); int ok=0,bad=0; ModuleWidget*w=m->createModuleWidget(); Module*M=w->module; 
   bool finite=true; stage="saving"; json_t*j=w->toJson(); for(auto&o:M?M->inputs:std::vector<Input>()){} if(M){ for(size_t k=0;k<M->inputs.size();k++)M->inputs[k].active=true; for(auto&o:M->outputs)o.active=true;
    stage="running"; for(int n=0;n<STEPS;n++){ for(size_t k=0;k<M->inputs.size();k++)M->inputs[k].value=5*sinf(2*M_PI*(110*(k+1))*n/44100.f); M->step(); for(auto&o:M->outputs) if(!std::isfinite(o.value))finite=false; } }
   stage="loading"; w->fromJson(j); if(finite&&w->box.size.x>0&&m->name!="?")ok++; else {bad++;printf("  BAD %s finite=%d w=%f\n",m->slug.c_str(),finite,w->box.size.x);} fflush(stdout); _exit(bad); }
  printf("%s %s: %d modules ran, %d bad\n",p->slug.c_str(),p->version.c_str(),ok,bad); }
 // Sound check: MI ADSR (v1 source) opened by a gate, controls level of MI... print shape
 if(ps.size()==2&&has(ps[0],"EvenVCO")&&has(ps[1],"ADSR")){ Plugin*B=ps[0],*A=ps[1]; auto*vco=B->models.size()?get(B,"EvenVCO")->createModuleWidget():0; auto*env=get(A,"ADSR")->createModuleWidget();
  Module*V=vco->module,*E=env->module; V->inputs[0].active=true; for(auto&o:V->outputs)o.active=true;
  for(float volts:{0.f,1.f}){ int x=0; float last=0,pk=0; for(int n=0;n<44100;n++){ V->inputs[0].value=volts; V->step(); float s=V->outputs[1].value; if(last<=0&&s>0)x++; last=s; pk=std::max(pk,fabsf(s)); } printf("EvenVCO %+.0fV pitch: %d Hz, peak %.2f V\n",volts,x,pk);}
  E->inputs[4].active=true; for(int k=0;k<4;k++){ E->inputs[4].value=k<2?10.f:0.f; for(int n=0;n<44100;n++)E->step(); printf("ADSR after %d s, gate %s: %.2f V\n",k+1,k<2?"on":"off",E->outputs[0].value);} }
 fflush(stdout); _exit(0); }
