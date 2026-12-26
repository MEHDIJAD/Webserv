// tests/cgi_test.cpp — clean rewrite, all paths use TEST_ROOT isolation
// Compile: c++ -Wall -Wextra -Werror -std=c++98
//   tests/cgi_test.cpp src/cgi/CGI.cpp src/executor/Executor.cpp
//   src/response/ResponseBuilder.cpp src/router/Router.cpp
//   -I./include -o cgi_test && ./cgi_test
#define TEST_ROOT "/tmp/webserv_test"

#include "../src/cgi/CGI.hpp"
#include "../src/executor/Executor.hpp"
#include "../src/response/ResponseBuilder.hpp"
#include "../src/router/Router.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>

static int g_pass = 0;
static int g_fail = 0;

void assert_true(const char *name, bool c) {
    if (c) { cout << "\033[32m[PASS]\033[0m " << name << endl; g_pass++; }
    else   { cout << "\033[31m[FAIL]\033[0m " << name << endl; g_fail++; }
}
void assert_int(const char *name, int got, int exp) {
    if (got == exp) { cout << "\033[32m[PASS]\033[0m " << name << endl; g_pass++; }
    else { cout << "\033[31m[FAIL]\033[0m " << name << " -- got " << got << " expected " << exp << endl; g_fail++; }
}
void assert_sub(const char *name, const string &h, const string &n) {
    if (h.find(n) != string::npos) { cout << "\033[32m[PASS]\033[0m " << name << endl; g_pass++; }
    else { cout << "\033[31m[FAIL]\033[0m " << name << " -- missing [" << n << "]" << endl; g_fail++; }
}
void section(const char *t) { cout << "\n\033[1;34m== " << t << " ==\033[0m\n"; }

ServerConfig makeTestConfig() {
    ServerConfig cfg;
    cfg.port = 8080; cfg.server_name = "localhost"; cfg.max_body_size = 10485760;
    LocationBlock loc;
    loc.prefix = "/cgi-bin/";
    loc.methods.push_back("GET"); loc.methods.push_back("POST");
    loc.root = string(TEST_ROOT) + "/cgi-bin";
    loc.cgi_ext = ".php"; loc.cgi_binary = "/usr/bin/php-cgi";
    cfg.locations.push_back(loc);
    std::sort(cfg.locations.begin(), cfg.locations.end(), LocationSorter());
    return cfg;
}
HttpRequest makeRequest(const string &m, const string &u) {
    HttpRequest r; r.method=m; r.uri=u; r.version="HTTP/1.1";
    r.headers["host"]="localhost"; r.is_complete=true; r.error_code=0; r.server_idx=0;
    return r;
}

// Helper to simulate the Server's epoll behavior in a blocking Unit Test
void wait_for_cgi(ClientData &client) {
    if (client.cgi_pid <= 0) return;

    int status;
    time_t start = time(NULL);
    bool timed_out = false;

    while (true) {
        pid_t res = waitpid(client.cgi_pid, &status, WNOHANG);
        if (res > 0) break;
        if (time(NULL) - start > CGI_TIMEOUT_SEC) {
            timed_out = true;
            kill(client.cgi_pid, SIGKILL);
            waitpid(client.cgi_pid, &status, 0);
            break;
        }
        usleep(10000); 
    }

    if (timed_out) {
        ResponseBuilder rb;
        ServerConfig sc;
        client.response = rb.buildError(504, sc);
    } else if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        ResponseBuilder rb;
        ServerConfig sc;
        client.response = rb.buildError(502, sc);
    } else {
        // Drain pipe (simulates epoll handleCgiRead)
        char buf[4096];
        string output;
        while (true) {
            ssize_t n = read(client.cgi_stdout_fd, buf, sizeof(buf));
            if (n <= 0) break;
            output.append(buf, n);
        }
        client.response = CGI::parseCgiOutput(output);
    }

    if (client.cgi_stdout_fd != -1) close(client.cgi_stdout_fd);
    if (!client.cgi_in_path.empty()) unlink(client.cgi_in_path.c_str());
    client.cgi_pid = 0;
    client.cgi_stdout_fd = -1;
}

int main() {
    system("mkdir -p " TEST_ROOT "/cgi-bin");
    ServerConfig cfg = makeTestConfig();

    // MONDAY -- buildEnvp
    section("MONDAY -- CGI::buildEnvp()");
    HttpRequest req = makeRequest("POST", "/cgi-bin/hello.php");
    req.query_string = "name=42&color=blue"; req.body = "post body here";
    req.headers["content-type"] = "application/x-www-form-urlencoded";
    req.headers["cookie"] = "session_id=abc123";
    req.headers["x-custom-header"] = "myvalue";
    RouterDirective d;
    d.resolved_path = string(TEST_ROOT) + "/cgi-bin/hello.php";
    d.cgi_binary = "/usr/bin/php-cgi";
    char **envp = CGI::buildEnvp(req, d, cfg);
    bool fmethod=false,fquery=false,fcookie=false,fredir=false,fclen=false,
         fctype=false,fcustom=false,fgw=false,fsw=false,fsrvname=false;
    for (int i=0;envp[i];i++) {
        string e(envp[i]);
        if (e=="REQUEST_METHOD=POST")             fmethod=true;
        if (e=="QUERY_STRING=name=42&color=blue") fquery=true;
        if (e=="HTTP_COOKIE=session_id=abc123")   fcookie=true;
        if (e=="REDIRECT_STATUS=200")             fredir=true;
        if (e.substr(0,15)=="CONTENT_LENGTH=")   fclen=true;
        if (e.substr(0,13)=="CONTENT_TYPE=")     fctype=true;
        if (e=="HTTP_X_CUSTOM_HEADER=myvalue")    fcustom=true;
        if (e=="GATEWAY_INTERFACE=CGI/1.1")       fgw=true;
        if (e=="SERVER_SOFTWARE=webserv/1.0")     fsw=true;
        if (e=="SERVER_NAME=localhost")            fsrvname=true;
    }
    assert_true("MON - REQUEST_METHOD=POST",          fmethod);
    assert_true("MON - QUERY_STRING reflected",       fquery);
    assert_true("MON - HTTP_COOKIE",                  fcookie);
    assert_true("MON - REDIRECT_STATUS=200",          fredir);
    assert_true("MON - CONTENT_LENGTH present",       fclen);
    assert_true("MON - CONTENT_TYPE present",         fctype);
    assert_true("MON - HTTP_X_CUSTOM_HEADER",         fcustom);
    assert_true("MON - GATEWAY_INTERFACE=CGI/1.1",    fgw);
    assert_true("MON - SERVER_SOFTWARE=webserv/1.0",  fsw);
    assert_true("MON - SERVER_NAME=localhost (real cfg)", fsrvname);
    req.headers["authorization"] = "Basic dXNlcjpwYXNz";
    char **envp2 = CGI::buildEnvp(req, d, cfg);
    bool fauth=false;
    for (int i=0;envp2[i];i++)
        if (string(envp2[i]).substr(0,19)=="HTTP_AUTHORIZATION=") fauth=true;
    assert_true("MON - authorization STRIPPED", !fauth);
    CGI::freeEnvp(envp); CGI::freeEnvp(envp2);

    // TUESDAY -- runCgi
    section("TUESDAY -- Executor::runCgi()");
    if (access("/usr/bin/php-cgi", X_OK) != 0) {
        cout << "\033[33m[SKIP]\033[0m TUE -- php-cgi not found\n";
    } else {
        string php_path = string(TEST_ROOT) + "/cgi-bin/test_tuesday.php";
        { ofstream f(php_path.c_str());
          f << "<?php\necho \"Content-Type: text/html\\r\\n\\r\\n\";\n"
            << "echo \"METHOD=\".$_SERVER['REQUEST_METHOD'].\"\\n\";\n"
            << "echo \"QUERY=\".$_SERVER['QUERY_STRING'].\"\\n\";\n"
            << "if($_SERVER['REQUEST_METHOD']==='POST') echo \"BODY=\".file_get_contents('php://input').\"\\n\";\n"; }
        RouterDirective cd; cd.type=RUN_CGI; cd.resolved_path=php_path; cd.cgi_binary="/usr/bin/php-cgi";
        Executor exec;
        HttpRequest gr = makeRequest("GET","/cgi-bin/test_tuesday.php"); gr.query_string="name=youssef";
        ClientData gc; exec.runCgi(cd, gr, gc, cfg);
        wait_for_cgi(gc);
        assert_int("TUE - PHP GET -> 200", gc.response.status_code, 200);
        assert_sub("TUE - body has METHOD=GET", gc.response.body, "METHOD=GET");
        assert_sub("TUE - QUERY reflected", gc.response.body, "name=youssef");
        HttpRequest pr = makeRequest("POST","/cgi-bin/test_tuesday.php");
        pr.body="username=youssef&password=42"; pr.headers["content-type"]="application/x-www-form-urlencoded";
        ClientData pc; exec.runCgi(cd, pr, pc, cfg);
        wait_for_cgi(pc);
        assert_int("TUE - PHP POST -> 200", pc.response.status_code, 200);
        assert_sub("TUE - POST body BODY=", pc.response.body, "BODY=");
        string py_path = string(TEST_ROOT) + "/cgi-bin/test_hello.py";
        { ofstream f(py_path.c_str());
          f << "#!/usr/bin/env python3\nimport os\n"
            << "print(\"Content-Type: text/html\\r\\n\\r\\n\",end=\"\")\n"
            << "print(\"<p>QUERY=\"+os.environ.get(\"QUERY_STRING\",\"\")+\"</p>\")\n"; }
        system(("chmod +x " + py_path).c_str());
        RouterDirective pd; pd.type=RUN_CGI; pd.resolved_path=py_path; pd.cgi_binary="/usr/bin/python3";
        HttpRequest pyr = makeRequest("GET","/cgi-bin/test_hello.py"); pyr.query_string="lang=python";
        ClientData pyc; exec.runCgi(pd, pyr, pyc, cfg);
        wait_for_cgi(pyc);
        assert_int("TUE - Python CGI -> 200", pyc.response.status_code, 200);
        assert_sub("TUE - Python QUERY reflected", pyc.response.body, "lang=python");
    }

    // WEDNESDAY -- parseCgiOutput
    section("WEDNESDAY -- CGI::parseCgiOutput()");
    HttpResponse r1 = CGI::parseCgiOutput("Content-Type: text/html\r\nStatus: 200 OK\r\n\r\n<h1>OK</h1>");
    assert_int("WED - Status: 200", r1.status_code, 200);
    assert_true("WED - body correct", r1.body == "<h1>OK</h1>");
    assert_true("WED - content-type in headers", r1.headers.count("content-type") > 0);
    HttpResponse r2 = CGI::parseCgiOutput("Content-Type: text/plain\r\n\r\nplain text");
    assert_int("WED - no Status defaults to 200", r2.status_code, 200);
    HttpResponse r3 = CGI::parseCgiOutput("Status: 404 Not Found\r\nContent-Type: text/html\r\n\r\n<h1>404</h1>");
    assert_int("WED - Status: 404 respected", r3.status_code, 404);
    HttpResponse r4 = CGI::parseCgiOutput("Content-Type: text/html\n\n<p>python</p>");
    assert_int("WED - \\n\\n boundary handled", r4.status_code, 200);
    assert_true("WED - python body correct", r4.body == "<p>python</p>");
    HttpResponse r5 = CGI::parseCgiOutput("");
    assert_true("WED - empty output handled gracefully", r5.body.empty() || r5.status_code == 200);

    // THURSDAY -- 502 and 504 Error Guards
    section("THURSDAY -- 502 and 504 Error Guards");
    if (access("/usr/bin/php-cgi", X_OK) != 0) {
        cout << "\033[33m[SKIP]\033[0m THU -- php-cgi not found\n";
    } else {
        string crash_path = string(TEST_ROOT) + "/cgi-bin/test_crash.php";
        string inf_path   = string(TEST_ROOT) + "/cgi-bin/test_infinite.php";
        { ofstream f(crash_path.c_str()); f << "<?php exit(1); ?>\n"; }
        { ofstream f(inf_path.c_str());   f << "<?php while(true) {} ?>\n"; }
        Executor exec_thu;
        RouterDirective crash_d; crash_d.type=RUN_CGI; crash_d.resolved_path=crash_path; crash_d.cgi_binary="/usr/bin/php-cgi";
        ClientData crash_c;
        exec_thu.runCgi(crash_d, makeRequest("GET","/cgi-bin/test_crash.php"), crash_c, cfg);
        wait_for_cgi(crash_c);
        assert_int("THU - crash.php -> 502 Bad Gateway", crash_c.response.status_code, 502);
        RouterDirective bad_d; bad_d.type=RUN_CGI; bad_d.resolved_path=crash_path; bad_d.cgi_binary="/usr/bin/no_such_binary_xyz";
        ClientData bad_c;
        exec_thu.runCgi(bad_d, makeRequest("GET","/cgi-bin/test_crash.php"), bad_c, cfg);
        wait_for_cgi(bad_c);
        assert_int("THU - nonexistent binary -> 500", bad_c.response.status_code, 500);
        RouterDirective inf_d; inf_d.type=RUN_CGI; inf_d.resolved_path=inf_path; inf_d.cgi_binary="/usr/bin/php-cgi";
        time_t ts = time(NULL); ClientData inf_c;
        cout << "   (Waiting " << CGI_TIMEOUT_SEC << "s for timeout test...)\n";
        exec_thu.runCgi(inf_d, makeRequest("GET","/cgi-bin/test_infinite.php"), inf_c, cfg);
        wait_for_cgi(inf_c);
        time_t elapsed = time(NULL) - ts;
        assert_int("THU - infinite.php -> 504", inf_c.response.status_code, 504);
        assert_true("THU - 504 fires within timeout+1s", elapsed <= CGI_TIMEOUT_SEC + 1);
    }

    cout << "\n\033[1;37m========================================\033[0m\n";
    cout << "  \033[32mPASS: " << g_pass << "\033[0m"
         << "  \033[31mFAIL: " << g_fail << "\033[0m"
         << "  TOTAL: " << (g_pass + g_fail) << "\n";
    cout << "\033[1;37m========================================\033[0m\n\n";
    return (g_fail > 0) ? 1 : 0;
}
