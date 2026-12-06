#include "version.h"
#include "lang.h"
#include "barnix.h"
#include "elf.h"
#include "linux_exec.h"
#include "linux_task.h"
#include "shell_parse.h"
#include "fs.h"
#include "keyboard.h"
#include "disk.h"

#define MAX_CMD SHELL_LINE_MAX
#include "permissions.h"
#include "settings.h"
#include "system_sound.h"
#include "acpi.h"

_Static_assert(SHELL_STAGES_MAX + 1 <= LINUX_TASK_LIMIT, "pipeline runner needs a parent task slot");
static char cmd[MAX_CMD];
static ShellPlan plan;
static struct { char user[MAX_USERNAME], cwd[256]; } sessions[8];
static int session_depth;

static void secret_input(char *out, int capacity, const char *prompt) {
    print(CYAN,prompt);int n=0;
    for(;;) {
        unsigned int key=getch();
        if(key=='\n')break;
        if(key=='\b') { if(n)n--;continue; }
        if(key>=' ' && key<='~' && n<capacity-1)out[n++]=key;
    }
    out[n]=0;println(WHITE,"");
}
static void do_login(void) {
    char user[MAX_USERNAME],password[MAX_PASSWORD],confirm[MAX_PASSWORD];
    if(disk_selection().id==DISK_RAM) {
        /* The live CD keeps everything in RAM: no accounts to ask for, the session is root. */
        if(fs_size("/etc/userpasswd.cfg")<0) { account_create("root","barnix"); account_create("live","barnix"); fs_sync(); }
        if(!switch_user("root","barnix")) {
            input_history_clear();clear();settings_load();
            print(GREEN,tr("Welcome, "));println(GREEN,get_current_user());
            system_sound(SYSTEM_SOUND_START);
            return;
        }
    }
    if(fs_size("/etc/userpasswd.cfg")<0) {
        println(YELLOW,tr("First start: create root and your personal account."));
        do {
            secret_input(password,sizeof(password),tr("New root password: "));
            secret_input(confirm,sizeof(confirm),tr("Repeat root password: "));
        } while(!*password || strcmp(password,confirm) || account_create("root",password));
        for(;;) {
            input(user,sizeof(user),tr("New username: "));
            secret_input(password,sizeof(password),tr("New user password: "));
            secret_input(confirm,sizeof(confirm),tr("Repeat user password: "));
            if(strcmp(user,"root") && !strcmp(password,confirm) && !account_create(user,password))break;
            println(RED,tr("Invalid or duplicate username, empty password, or passwords differ."));
        }
        fs_sync();
    }
    for(;;) {
        input(user,sizeof(user),tr("Login: "));
        secret_input(password,sizeof(password),tr("Password: "));
        if(!authenticate_user(user,password) && !switch_user(user,password))break;
        println(RED,tr("Login failed. Try again."));system_sound(SYSTEM_SOUND_ERROR);
    }
    memset(password,0,sizeof(password));memset(confirm,0,sizeof(confirm));
    input_history_clear();clear();settings_load();
    print(GREEN,tr("Welcome, "));println(GREEN,get_current_user());
    system_sound(SYSTEM_SOUND_START);
}
extern const unsigned char bssh_runner_start[], bssh_runner_end[];

/* How a command ended: quiet grey when it went well, red otherwise. */
static void report(const char *what, int value, int failed)
{
    int color = failed || value ? RED : DARK_GREY;
    print(color, what); print_int(color, value); println(color, "");
}
static void execute(int argc, const char *const *argv)
{
    if (plan.compound) {
        const char *args[] = {"bssh-run", cmd};
        int status;
        int error = linux_run_image(bssh_runner_start, bssh_runner_end - bssh_runner_start, 2, args, &status);
        console_finish_line();
        report(error ? tr("Linux load error: ") : tr("program exited: "), error ? error : status, error != 0);
        return;
    }
    if(!strcmp(argv[0],"su")||!strcmp(argv[0],"sudo")||!strcmp(argv[0],"useradd")) {
        /* Commands live in /usr/bin (and /bin still names them): an ACL on either denies. */
        char path[48];strcpy(path,"/usr/bin/");strcat(path,argv[0]);
        if(!check_permission(path,'x')||!check_permission(path+4,'x')){println(RED,tr("Permission denied"));return;}
    }
    if (!strcmp(argv[0],"su")) {
        if(argc>2 || session_depth==8){println(RED,"su [USER] (maximum 8 nested sessions)");return;}
        strcpy(sessions[session_depth].user,get_current_user());
        fs_getcwd(sessions[session_depth].cwd,sizeof(sessions[session_depth].cwd));
        char password[MAX_PASSWORD]="";
        if(!permissions_root())secret_input(password,sizeof(password),tr("Password: "));
        if(switch_user(argc==2?argv[1]:"root",password)){println(RED,tr("Authentication failed"));system_sound(SYSTEM_SOUND_ERROR);}
        else {session_depth++;input_history_clear();clear();settings_load();}
        memset(password,0,sizeof(password));return;
    }
    if (!strcmp(argv[0],"sudo")) {
        if(argc<2){println(RED,"sudo COMMAND [ARGS] (root password required)");return;}
        char password[MAX_PASSWORD]="",previous[MAX_USERNAME],cwd[256];
        int depth=session_depth;
        strcpy(previous,get_current_user());fs_getcwd(cwd,sizeof(cwd));
        if(!permissions_root()) {
            secret_input(password,sizeof(password),"[sudo] root password: ");
            if(authenticate_user("root",password)){memset(password,0,sizeof(password));println(RED,tr("Authentication failed"));system_sound(SYSTEM_SOUND_ERROR);return;}
        }
        memset(password,0,sizeof(password));permissions_restore("root");
        execute(argc-1,argv+1);
        session_depth=depth;permissions_restore(previous);fs_cd(cwd);settings_load();return;
    }
    if (!strcmp(argv[0],"useradd")) {
        if(argc!=2 || !permissions_root()){println(RED,"useradd USER requires root");return;}
        char password[MAX_PASSWORD],confirm[MAX_PASSWORD];
        secret_input(password,sizeof(password),"New password: ");
        secret_input(confirm,sizeof(confirm),"Repeat password: ");
        if(strcmp(password,confirm) || account_create(argv[1],password))println(RED,tr("Cannot create user"));
        else println(GREEN,tr("User created"));
        memset(password,0,sizeof(password));memset(confirm,0,sizeof(confirm));return;
    }
    if (!strcmp(argv[0],"exit") || !strcmp(argv[0],"logout")) {
        if(!strcmp(argv[0],"exit") && session_depth) {
            session_depth--;permissions_restore(sessions[session_depth].user);
            fs_cd(sessions[session_depth].cwd);input_history_clear();clear();settings_load();
        } else {session_depth=0;input_history_clear();clear();permissions_restore("root");do_login();}
        return;
    }
    if (!strcmp(argv[0], "acpi")) { acpi_report(); return; }
    if (!strcmp(argv[0], "reboot")) { println(WHITE, tr("Restarting...")); acpi_reboot(); return; }
    if (!strcmp(argv[0], "poweroff")) {
        println(WHITE, tr("Powering off..."));
        int error = acpi_poweroff();
        println(RED, error == -3 ? tr("The machine did not power off") : error == -2 ? tr("No sleep state S5 in the ACPI tables") : tr("ACPI is not available on this machine"));
        return;
    }
    if (!strcmp(argv[0], "sounds")) {
        if (argc == 2 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
            char path[96]; user_config_path("sounds.cfg", path);
            if (fs_write(path, argv[1], strlen(argv[1]))) println(RED, tr("Cannot save user settings"));
            system_sound_enable(argv[1][1] == 'n');
        } else if (argc != 1) { println(RED, "usage: sounds [on|off]"); return; }
        println(WHITE, system_sound_enabled() ? "Shell sounds are on" : "Shell sounds are off");
        return;
    }
    if (!strcmp(argv[0], "linux")) {
        if (argc < 2) { println(RED, "usage: linux /path/program [args]"); return; }
        int status;
        int error = linux_run(argv[1], argc - 1, (const char *const *)(argv + 1), &status);
        console_finish_line();
        report(error ? tr("Linux load error: ") : tr("Linux program exited: "), error ? error : status, error != 0);
        return;
    }
    char path[MAX_CMD + 10];
    const char *name = argv[0];
    if (!strchr(name, '/')) {
        strcpy(path, "/usr/bin/"); strcat(path, name); name = path;
        if (fs_size(path) < 0) {
            strcpy(path, "/bin/"); strcat(path, argv[0]);
            if (fs_size(path) < 0) { strcpy(path, "/usr/games/"); strcat(path, argv[0]); }   /* Debian's games */
            if (fs_size(path) < 0) { strcpy(path, "/usr/bin/"); strcat(path, argv[0]); }
        }
    }
    int status;
    if (elf_run(name, argc, (const char *const *)argv, &status) == 0) {
        console_finish_line();
        report(tr("program exited: "), status, 0);
    }
}

static void exec_cmd(void) {
    const char *error=shell_parse(cmd,&plan);
    if(error){print(RED,"bssh: ");println(RED,error);system_sound(SYSTEM_SOUND_ERROR);return;}
    if(plan.count)execute(plan.commands[0].argc,plan.commands[0].argv);
}

/* =========================================================
   main shell loop
   ========================================================= */

void bssh_main(void)
{
    // Initialize filesystem and users
    if (fs_init() != 0) {
        // Try with ram0
        if (disk_select("ram0") == 0) {
            fs_init();
        }
    }

    // Perform login
    do_login();

    banner(tr("Barnix Shell " BARNIX_VERSION));

    while (1)
    {
        print(CYAN, "bssh> ");

        input(cmd, MAX_CMD, "");

        exec_cmd();
    }
}
