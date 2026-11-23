#pragma once

#include "buffer.h"
#include "http_request.h"

#include <string>

typedef enum
{
    RECV_HTTP_ERROR = 0,
    RECV_HTTP_LINE,
    RECV_HTTP_HEAD,
    RECV_HTTP_BODY,
    RECV_HTTP_OVER
} HttpRecvStatus;
enum class chunkStatus
{
    HANDLE_LEN = 0,
    HANDLE_DATA,
    HANDLE_DATA_CRLF,
    HANDLE_TRAILERS,
    HANDLE_OVER
};
enum class chunkType
{
    PROCESS = 0,
    NEEDMORE,
    DONE,
    ERROR
};
// 请求更新上下文，接收的数据不是一条完整的数据
class Httpcontext
{
private:
    int _resp_status;            // 响应状态码
    HttpRecvStatus _recv_status; // 接收及解析状态
    HttpRequest _request;        // 已经解析得到的请求信息
    size_t nowBytes = 0;         // 对于这条请求已经处理请求头的字节数
    size_t nowCount = 0;         // 对于这条请求已经处理的请求头个数
    chunkStatus chunkBobyStatus = chunkStatus::HANDLE_LEN;
    chunkType chunkHandleType = chunkType::PROCESS;
    size_t chunkLen = 0;
    bool isChunk = false;
    size_t trailerCount=0;
    size_t trailerByte=0;
private:
    inline void Fail(int status)
    {
        _resp_status = status;
        _recv_status = RECV_HTTP_ERROR;
    }
    bool RecvHttpLine(Buffer *buff);
    bool RecvHttpHead(Buffer *buff, bool &isChunked);
    bool RecvHttpBody(Buffer *buff);
    bool RecvHttpBody_chunk(Buffer *buff);
    bool handleChunkLen(Buffer *buf);
    bool handleChunkData(Buffer *buf);
    bool handleChunkCRLF(Buffer *buf);
    bool handleChunkTrailers(Buffer *buf);
    inline bool handleChunkOver()
    {
        if (chunkBobyStatus != chunkStatus::HANDLE_OVER)
        {
            chunkHandleType = chunkType::ERROR;
            return false;
        }
        _recv_status = RECV_HTTP_OVER;
        chunkHandleType = chunkType::DONE;
        DBG_LOG("handle chunk data over");
        return true;
    }
    bool ParseHttpLine(const std::string &line);
    bool ParseHttpHead(std::string &head);

public:
    Httpcontext() : _resp_status(200), _recv_status(RECV_HTTP_LINE) {}
    void Reset()
    {
        _resp_status = 200;
        _recv_status = RECV_HTTP_LINE;
        _request.Reset();
        nowBytes = 0;
        nowCount = 0;
        isChunk = false;
        chunkBobyStatus=chunkStatus::HANDLE_LEN;
        chunkHandleType=chunkType::PROCESS;
        chunkLen = 0;
        trailerByte=0;
        trailerCount=0;
    }
    int GetRespStatus()
    {
        return _resp_status;
    }
    HttpRecvStatus GetRecvStatus()
    {
        return _recv_status;
    }
    HttpRequest &GetRequest()
    {
        return _request;
    }
    void RecvHttpRequest(Buffer *buff);
};
