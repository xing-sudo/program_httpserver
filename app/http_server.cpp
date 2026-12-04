// HTTP Server 测试 main
// 构建：cmake --build build --target http_server
// 运行：./build/http_server（需要当前目录存在 wwwroot/index.html）
#include "http_server.h"
#include "http_ai.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <signal.h>

// 用法：./http_server [port] [thread_count]
//   port         默认 8080
//   thread_count 从属 IO 线程数，0 表示只用主线程（便于压测对比单核/多核扩展比）
int main(int argc, char *argv[])
{
    // struct sigaction sa;
    // sa.sa_handler = [](int)
    // {

    //     //we will add the stop function to close the proccess
    // };
    // sigemptyset(&sa.sa_mask);
    // sa.sa_flags=0;
    // if(sigaction(SIGINT,&sa,NULL))
    // {
    //     perror("init signal fail");
    //     abort();
    // }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    const int port = (argc > 1) ? std::atoi(argv[1]) : 8080;
    const int thread_count = (argc > 2) ? std::atoi(argv[2]) : 0;

    // 1. 创建 HttpServer，端口 port，60秒无活动超时
    HttpServer::getInstance(port, 60);

    // 2. 设置静态资源根目录（提前创建好 ./wwwroot 目录）
    HttpServer::getInstance().SetBaseDir("./wwwroot");

    // 3. 设置线程数
    HttpServer::getInstance().SetThreadCount(thread_count);

    // ---------------------------------------------------------------
    // 4. 注册动态路由
    // ---------------------------------------------------------------

    // GET /hello  ——  返回纯文本
    HttpServer::getInstance().Get("/hello", [](const HttpRequest &req, HttpResponse *rsp)
                                  {
        rsp->Setcontent("<h1>Hello, World!</h1>", "text/html");
        rsp->_status = 200; });

    // GET /info  ——  返回请求信息（调试用）
    HttpServer::getInstance().Get("/info", [](const HttpRequest &req, HttpResponse *rsp)
                                  {
        std::string body;
        body += "<html><body>";
        body += "<h2>Request Info</h2>";
        body += "<p>Method: " + req._method + "</p>";
        body += "<p>Path: " + req._path + "</p>";
        body += "<p>Version: " + req.GetVersion() + "</p>";
        body += "<h3>Headers:</h3><ul>";
        for (auto& h : req._headers) {
            body += "<li>" + h.first + ": " + h.second + "</li>";
        }
        body += "</ul>";
        if (!req._params.empty()) {
            body += "<h3>Query Params:</h3><ul>";
            for (auto& p : req._params) {
                body += "<li>" + p.first + " = " + p.second + "</li>";
            }
            body += "</ul>";
        }
        body += "</body></html>";
        rsp->Setcontent(body, "text/html");
        rsp->_status = 200; });

    // GET /echo?msg=xxx  ——  把查询参数 msg 回显回去
    HttpServer::getInstance().Get("/echo", [](const HttpRequest &req, HttpResponse *rsp)
                                  {
        std::string msg = req.GetParam("msg");
        if (msg.empty()) {
            rsp->Setcontent("<p>请在 URL 后面加 ?msg=你的消息</p>", "text/html");
        } else {
            rsp->Setcontent("<p>你说的是：" + msg + "</p>", "text/html");
        }
        rsp->_status = 200; });

    // POST /submit  ——  接收 POST body 并回显
    HttpServer::getInstance().Post("/submit", [](const HttpRequest &req, HttpResponse *rsp)
                                   {
        std::string body;
        body += "<html><body>";
        body += "<h2>POST Body Received:</h2>";
        body += "<pre>" + req._body + "</pre>";
        body += "</body></html>";
        rsp->Setcontent(body, "text/html");
        rsp->_status = 200; });
    // Ai 服务
    HttpServer::getInstance().Post("^/api/chat$", [](const HttpRequest &req, HttpResponse *rsp)
                                   { ChatRequest::handlerAiReq(req, rsp, DeepSeekClient::ptr()); });
    // GET /redirect  ——  301 重定向到 /hello
    HttpServer::getInstance().Get("/redirect", [](const HttpRequest &req, HttpResponse *rsp)
                                  { rsp->SetRedirect("/hello", 301); });

    // ---------------------------------------------------------------
    // 5. 启动服务器（阻塞）
    // ---------------------------------------------------------------
    printf("[HttpServer] Listening on port %d, io threads=%d...\n", port, thread_count);
    printf("[HttpServer] Static dir: ./wwwroot\n");
    printf("[HttpServer] Routes: /hello  /info  /echo?msg=xxx  /submit(POST)  /redirect\n");
    // printf("Signal 2 has shield please use the kill -9 %u",getpid());
    HttpServer::getInstance().Listen();
    curl_global_cleanup();

    return 0;
}
