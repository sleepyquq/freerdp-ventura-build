// Intel macOS 13. No network traffic, user data or app code runs in this helper.
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/event.h>
#include <sys/ioctl.h>
#include <sys/sockio.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <net/if.h>
#include <libproc.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <spawn.h>
#include <syslog.h>
extern uint32_t notify_register_file_descriptor(const char *, int *, int, int *);
#define TOPIC "local.nativerdp.awdl.start"
#define MARKER "/private/var/run/local.nativerdp.awdl.restore"
#define PREFIX "/Applications/NativeRDP.app/Contents/"
static volatile sig_atomic_t stop;
static void finish(int s) { (void)s; stop=1; }
static int match(const char *s) {
    if (!strncmp(s,"sdl-freerdp",11)) s+=11;
    else if (!strncmp(s,"sfreerdp",8)) s+=8;
    else return 0;
    return s[strspn(s,"0123456789")]==0;
}
static int in_app(const char *s) {
    return !strncmp(s,PREFIX,sizeof(PREFIX)-1);
}
static int is_client(pid_t pid) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return pid>0 && proc_pidpath(pid,path,sizeof(path))>0 &&
        in_app(path) && match(strrchr(path,'/')+1);
}
struct results { pid_t client; int launcher, unknown, alive; };
static int scan(struct results *out,pid_t monitor) {
    int mib[]={CTL_KERN,KERN_PROC,KERN_PROC_ALL,0};
    size_t len=0;
    if(sysctl(mib,4,NULL,&len,NULL,0)<0 || !len) return -1;
    len+=64*sizeof(struct kinfo_proc);
    struct kinfo_proc *list=malloc(len);
    if (!list) return -1;
    if(sysctl(mib,4,list,&len,NULL,0)<0 || !len){free(list);return -1;}
    for (size_t i=0;i<len/sizeof(*list);i++){
        const struct extern_proc *p=&list[i].kp_proc;
        if(p->p_stat==SZOMB || p->p_pid<=0) continue;
        if(p->p_pid==monitor && p->p_stat!=SSTOP) out->alive=1;
        const char *name=p->p_comm;
        if (!monitor && !match(name) && strcmp(name,"NativeRDP")) continue;
        char path[PROC_PIDPATHINFO_MAXSIZE];
        if(proc_pidpath(p->p_pid,path,sizeof(path))<=0 || !in_app(path)) continue;
        if(match(strrchr(path,'/')+1)) out->client=p->p_pid;
        else if(!strcmp(path,PREFIX "MacOS/NativeRDP")) out->launcher=1;
        else if(strstr(path,"/Helpers/") && strstr(path,"/Contents/MacOS/")) out->unknown=1;
    }
    free(list);
    return 0;
}

// Public Darwin KEV ABI (bsd/sys/kern_event.h, bsd/sys/sys_domain.h).
// The cross SDK omits kern_event.h. Use fixed-size, bounded records.
#include <net/net_kev.h>
#include <time.h>
struct dlfilter { uint32_t vendor,cls,sub; };
struct dlmsg {
    uint32_t size,vendor,cls,sub,id,code,family,unit;
    char name[IFNAMSIZ];
};
_Static_assert(sizeof(struct dlmsg)==48, "unexpected Darwin interface layout");
static int subscribe(int kq){
    int s=socket(PF_SYSTEM,SOCK_RAW,1); // SYSPROTO_EVENT
    if(s<0) return -1;
    struct dlfilter f={1,1,KEV_DL_SUBCLASS};
    struct kevent ev;
    EV_SET(&ev,s,EVFILT_READ,EV_ADD,0,0,NULL);
    if(fcntl(s,F_SETFD,FD_CLOEXEC)<0 ||
       ioctl(s,_IOW('e',2,struct dlfilter),&f)<0 ||
       kevent(kq,&ev,1,NULL,0,NULL)<0){close(s);return -1;}
    return s;
}
static int drain(int s){
    int changed=0;
    for(int i=0;i<64;i++){
        struct dlmsg m;
        ssize_t n=recv(s,&m,sizeof(m),MSG_DONTWAIT);
        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
        if(n<0 && errno==EINTR) continue;
        if(n<=0) return -1;
        if(n<(ssize_t)sizeof(m) || m.size<sizeof(m) || m.vendor!=1 ||
           m.cls!=1 || m.sub!=KEV_DL_SUBCLASS || m.unit!=0 ||
           memcmp(m.name,"awdl",5)!=0) continue;
        if(m.code==KEV_DL_SIFFLAGS || m.code==KEV_DL_LINK_ON ||
           m.code==KEV_DL_IF_ATTACHED) changed=1;
    }
    return changed;
}
static int flags(void) {
    struct ifreq req={0};
    strcpy(req.ifr_name,"awdl0");
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if(fd<0) return -1;
    int rc=ioctl(fd,SIOCGIFFLAGS,&req);
    close(fd);
    return rc<0 ? -1 : !!(req.ifr_flags & IFF_UP);
}
static int owned(void){return access(MARKER,F_OK)==0;}
static int change(int up){
    char *args[]={"/sbin/ifconfig","awdl0",up?"up":"down",NULL};
    char *env[]={"PATH=/usr/bin:/bin:/usr/sbin:/sbin",NULL};
    pid_t child;
    if(posix_spawn(&child,args[0],NULL,NULL,args,env)) return -1;
    int status;
    while(waitpid(child,&status,0)<0) if(errno!=EINTR) return -1;
    return WIFEXITED(status) && !WEXITSTATUS(status) && flags()==up ? 0 : -1;
}
static int reconcile(int active){
    if(!active && !owned()) return 0;
    int state=flags();
    if(state<0) return -1;
    if(active){
        if(!state) return 0;
        if(mkdir(MARKER,0700) && errno!=EEXIST) return -1;
        // Bound retries if the OS persistently forces the link up.
        static uint64_t last;
        uint64_t now=clock_gettime_nsec_np(CLOCK_MONOTONIC);
        if(last && now-last<150000000ULL) usleep(150000);
        last=now;
        if(change(0)) return -1;
        syslog(LOG_NOTICE,"AWDL paused for FreeRDP");
    } else {
        if(!state && change(1)) return -1;
        if(rmdir(MARKER) && errno!=ENOENT) return -1;
        syslog(LOG_NOTICE,"AWDL restored");
    }
    return 0;
}
static int inspect(pid_t monitor){
    struct results r={0};
    if(scan(&r,monitor)) return 20;
    if(!r.alive) return 21;
    if(!r.client) return r.unknown?22:owned()?23:0;
    int f=flags();
    return f<0?24:f?25:0;
}
int main(int argc,char **argv){
    if(argc==3 && !strcmp(argv[1],"--inspect")) return inspect(atoi(argv[2]));
    if(argc==2 && !strcmp(argv[1],"--probe")){
        struct results r={0};
        if(scan(&r,0)) return 2;
        printf("client=%d launcher=%d awdl_up=%d owned=%d\n",r.client,r.launcher,flags(),owned());
        return 0;
    }
    if(argc!=1 || geteuid()!=0) return 1;
    umask(077);
    signal(SIGTERM,finish);signal(SIGINT,finish);signal(SIGHUP,finish);
    int kq=kqueue(), fd=-1,token=0;
    if(kq<0) return 1;
    struct kevent ev;
    if(notify_register_file_descriptor(TOPIC,&fd,0,&token)==0){
        EV_SET(&ev,fd,EVFILT_READ,EV_ADD,0,0,NULL);
        if(kevent(kq,&ev,1,NULL,0,NULL)<0) fd=-1;
    } else fd=-1;
    pid_t cached=0,watched=0;
    int burst=0;
    int events=-1;
    while(!stop){
        int delay=0;
        if(!is_client(cached)){
            struct results r={0};
            if(scan(&r,0)){sleep(1);continue;}
            cached=r.client;
            if(!cached) delay=burst?100:r.launcher?1000:fd<0?3000:0;
        }
        if(cached){
            burst=0;
            if(events<0){
                events=subscribe(kq);
                syslog(LOG_NOTICE,events<0?"AWDL listener unavailable, retrying":"AWDL link listener ready");
            }
            if(watched!=cached){
                EV_SET(&ev,cached,EVFILT_PROC,EV_ADD|EV_ONESHOT,NOTE_EXIT,0,NULL);
                if(!kevent(kq,&ev,1,NULL,0,NULL)) watched=cached;
                else if(errno==ESRCH){cached=0;continue;}
            }
            if(events<0 || watched!=cached) delay=2000;
        } else if(events>=0){close(events);events=-1;}
        int retry=reconcile(cached!=0);
        if(retry) delay=2000;
        if(stop) break;
        if(burst) --burst;
        struct timespec timeout={delay/1000,(delay%1000)*1000000L};
        int n;
        for(;;){
            n=kevent(kq,NULL,0,&ev,1,delay?&timeout:NULL);
            if(n<=0 || events<0 || ev.filter!=EVFILT_READ || ev.ident!=(uintptr_t)events) break;
            int changed=drain(events);
            if(changed<0 || (ev.flags & (EV_ERROR|EV_EOF))){
                close(events);events=-1;sleep(1);break;
            }
            if(retry || delay){sleep(1);break;}
            if(changed || stop) break;
        }
        if(n<0){if(errno==EINTR) continue;return 2;}
        if(n && ev.filter==EVFILT_READ){
            if(ev.ident!=(uintptr_t)fd) continue;
            uint32_t msg;
            if(read(fd,&msg,sizeof(msg))!=sizeof(msg)) return 3;
            if(!cached) burst=24;
        } else if(n && ev.filter==EVFILT_PROC){
            if((pid_t)ev.ident==cached) cached=0;
            if((pid_t)ev.ident==watched) watched=0;
        }
    }
    return reconcile(0)!=0;
}
