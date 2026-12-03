#include <stddef.h>
#include <stdint.h>

enum { SYS_GETPID=0, SYS_TICKS=1, SYS_EXIT=2, SYS_WRITE=4, SYS_READ=5, SYS_LS=6, SYS_CAT=7, SYS_WRITEFILE=8, SYS_DELETEFILE=9 };
static long call2(long number, long a, long b) {
    long result;
    __asm__ volatile ("int $0x80" : "=a"(result) : "a"(number), "D"(a), "S"(b) : "memory","rcx","r11");
    return result;
}
static long call1(long number, long a) {
    long result;
    __asm__ volatile ("int $0x80" : "=a"(result) : "a"(number), "D"(a) : "memory","rcx","r11");
    return result;
}
static long call3(long number, long a, long b, long c) {
    long result;
    __asm__ volatile ("int $0x80" : "=a"(result) : "a"(number), "D"(a), "S"(b), "d"(c) : "memory","rcx","r11");
    return result;
}
static __attribute__((noreturn)) void exit_with_clobbered_rbx(long code) {
    long number = SYS_EXIT;
    __asm__ volatile (
        "movabsq $0x1122334455667788, %%rbx\n\t"
        "int $0x80\n\t"
        "ud2"
        : "+a"(number) : "D"(code) : "memory","rcx","r11");
    for (;;) __asm__ volatile("pause");
}

static size_t length(const char *s) { size_t n=0; while(s[n]) n++; return n; }
static int equal(const char *a,const char *b) {
    size_t i=0; while(a[i] && b[i] && a[i]==b[i]) i++; return a[i]==0 && b[i]==0;
}
static void write_text(const char *s) { (void)call2(SYS_WRITE,(long)s,(long)length(s)); }
static void write_n(const char *s,size_t n) { (void)call2(SYS_WRITE,(long)s,(long)n); }
static void read_line(char *buffer,size_t capacity) {
    size_t used=0;
    while(used+1<capacity) {
        char ch=0; long result=call2(SYS_READ,(long)&ch,1);
        if(result<0) { __asm__ volatile("pause"); continue; }
        if(ch=='\r') continue;
        if(ch=='\n') { write_text("\r\n"); break; }
        if(ch=='\b') { if(used) { used--; write_text("\b \b"); } continue; }
        if((unsigned char)ch>=32 && (unsigned char)ch<127) {
            buffer[used++]=ch; write_n(&ch,1);
        }
    }
    buffer[used]=0;
}
static void command(char *line) {
    while(*line==' ') line++;
    if(*line==0) return;
    char *arg=line; while(*arg && *arg!=' ') arg++;
    if(*arg) { *arg++=0; while(*arg==' ') arg++; }
    if(equal(line,"help")) {
        write_text("Commands: help, clear, uname, pid, pwd, ls [path], cat <path>, write <path> <text>, rm <path>, echo <text>, exit\r\n");
    } else if(equal(line,"clear")) {
        write_text("\033[2J\033[H");
    } else if(equal(line,"uname")) {
        write_text("ASTEROID OS 0.3F x86_64 (C kernel / Ring 3 shell)\r\n");
    } else if(equal(line,"pid")) {
        char out[16]; size_t n=0; unsigned long v=(unsigned long)call1(SYS_GETPID,0);
        char rev[16]; size_t k=0; do { rev[k++]=(char)('0'+v%10); v/=10; } while(v && k<sizeof(rev));
        while(k) { out[n++]=rev[--k]; } out[n++]='\r'; out[n++]='\n'; write_n(out,n);
    } else if(equal(line,"pwd")) {
        write_text("/\r\n");
    } else if(equal(line,"ls")) {
        if(*arg==0) arg="/";
        long r=call1(SYS_LS,(long)arg);
        if(r<0) write_text("ls: path not found or not a directory\r\n");
    } else if(equal(line,"cat")) {
        if(*arg==0) write_text("usage: cat <absolute-path>\r\n");
        else { long r=call1(SYS_CAT,(long)arg); if(r<0) write_text("cat: file not found or unreadable\r\n"); }
    } else if(equal(line,"write")) {
        char *filename=arg;
        char *payload=arg;
        while(*payload && *payload!=' ') payload++;
        if(*payload) { *payload++=0; while(*payload==' ') payload++; }
        if(*filename==0 || *payload==0) {
            write_text("usage: write /data/<name> <text>\r\n");
        } else {
            long result=call3(SYS_WRITEFILE,(long)filename,(long)payload,(long)length(payload));
            if(result<0) write_text("write: persistent path unavailable or write failed\r\n");
            else write_text("saved\r\n");
        }
    } else if(equal(line,"rm")) {
        if(*arg==0) write_text("usage: rm /data/<name>\r\n");
        else if(call1(SYS_DELETEFILE,(long)arg)<0) write_text("rm: file not found or storage unavailable\r\n");
        else write_text("deleted\r\n");
    } else if(equal(line,"echo")) {
        write_text(arg); write_text("\r\n");
    } else if(equal(line,"exit")) {
        write_text("Leaving ASTEROID shell.\r\n"); (void)call1(SYS_EXIT,0); for(;;) __asm__ volatile("pause");
    } else {
        write_text("command not found: "); write_text(line); write_text("\r\n");
    }
}
void shell_main(long argc,const char **argv) {
    (void)argc;
    if(argv!=0 && argv[1]!=0 && equal(argv[1],"--self-test")) {
        write_text("ASTEROID shell self-test\r\n");
        char help_cmd[]="help", uname_cmd[]="uname", ls_cmd[]="ls /", cat_cmd[]="cat /etc/asteroid-release";
        command(help_cmd); command(uname_cmd); command(ls_cmd); command(cat_cmd);
        char storage_path[]="/data/shell-self-test.txt";
        char storage_payload[]="shell-storage-ok";
        long stored=call3(SYS_WRITEFILE,(long)storage_path,(long)storage_payload,(long)length(storage_payload));
        if(stored==(long)length(storage_payload)) {
            long displayed=call1(SYS_CAT,(long)storage_path);
            long removed=call1(SYS_DELETEFILE,(long)storage_path);
            if(displayed!=(long)length(storage_payload) || removed!=0) {
                write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_FAILED\r\n");
                (void)call1(SYS_EXIT,1);
                for(;;) __asm__ volatile("pause");
            }
            write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_OK\r\n");
        } else if(stored==-19) {
            write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_UNAVAILABLE_OK\r\n");
        } else {
            write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_FAILED\r\n");
            (void)call1(SYS_EXIT,1);
            for(;;) __asm__ volatile("pause");
        }
        if(stored==(long)length(storage_payload)) {
            char traversal_path[]="/data/../etc";
            long bad_path=call3(SYS_WRITEFILE,(long)0xFFFF800000000000ULL,
                                (long)storage_payload,1);
            long bad_data=call3(SYS_WRITEFILE,(long)storage_path,
                                (long)0xFFFF800000000000ULL,1);
            long oversized=call3(SYS_WRITEFILE,(long)storage_path,
                                 (long)storage_payload,4001);
            long traversal=call1(SYS_DELETEFILE,(long)traversal_path);
            if(bad_path!=-14) write_text("ASTEROID OS: GUARD_BAD_PATH_RESULT\\r\\n");
            if(bad_data!=-14) write_text("ASTEROID OS: GUARD_BAD_DATA_RESULT\\r\\n");
            if(oversized!=-22) write_text("ASTEROID OS: GUARD_OVERSIZE_RESULT\\r\\n");
            if(traversal!=-2) write_text("ASTEROID OS: GUARD_TRAVERSAL_RESULT\\r\\n");
            if(bad_path!=-14 || bad_data!=-14 || oversized!=-22 || traversal!=-2) {
                write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_GUARDS_FAILED\r\n");
                (void)call1(SYS_EXIT,1);
                for(;;) __asm__ volatile("pause");
            }
            write_text("ASTEROID OS: USER_SHELL_PERSISTENT_STORAGE_GUARDS_OK\r\n");
        }
        write_text("ASTEROID OS: USER_SHELL_SELF_TEST_OK\r\n");
        exit_with_clobbered_rbx(0);
        for(;;) __asm__ volatile("pause");
    }
    write_text("\r\nASTEROID OS — user shell\r\nType 'help' for commands.\r\n");
    write_text("ASTEROID OS: USER_SHELL_PROMPT_READY_OK\r\n");
    for(;;) {
        write_text("asteroid> ");
        char line[128]; read_line(line,sizeof(line)); command(line);
    }
}

__attribute__((naked,noreturn)) void _start(void) {
    __asm__ volatile (
        "movq (%rsp), %rdi\n"
        "leaq 8(%rsp), %rsi\n"
        "call shell_main\n"
        "ud2\n"
    );
}
