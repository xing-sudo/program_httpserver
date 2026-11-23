#include "http_context.h"

#include <regex>
#include <string>
#include <string_view>
#include <vector>
#include <set>
#include <charconv>
#include <algorithm>

#include "http_utility.h"

constexpr size_t max_line_size = 8192u; // 最大行长度
constexpr size_t max_body_size = 30u * 1024u * 1024u;
constexpr size_t max_header_bytes = 64u * 1024u;
constexpr size_t max_header_count = 100u;
constexpr size_t max_comp_chunk_len = 100u; // 最大已完成chunk行长度
constexpr size_t max_chunk_len = 100u;      // 最大未完成chunk行字符串长度
constexpr size_t max_size_len = 2048;       // 最大转换长度
constexpr size_t max_length_trailer = 1024; // 最大trailer行长度
constexpr size_t max_trailer_limit = 1024;
constexpr size_t max_trailer_count = 100;        // 最大接收trailer的个数
constexpr size_t max_byte_trailer = 1024u * 16u; // 最大接收字节数
namespace
{
    bool isTrailerHeadInvalid(unsigned char src)
    {
        return std::isalnum(src) || std::string_view("!#$%&'*+-.^_`|~").find(src) != std::string_view::npos || std::isalpha(src);
    }

    bool IsValidFieldValue(std::string_view value)
    {
        for (unsigned char c : value)
        {
            if (c == 0 || c == '\r' || c == '\n' ||
                (c < 0x20 && c != '\t'))
            {
                return false;
            }
        }
        return true;
    }
};
bool Httpcontext::RecvHttpLine(Buffer *buff)
{
    ERR_LOG("");
    if (_recv_status != RECV_HTTP_LINE)
    {
        return false;
    }
    std::string line = buff->Getline();
    if (line.size() == 0)
    { // 如果buff中的可读数据比最大长度还大但还是不足一行，那一定是有问题的
        if (buff->ReadAbleSize() > max_line_size)
        {
            Fail(414); // URI Too Long
            return false;
        }
        // 数据不够再等等
        return true;
    }
    if (line.size() > max_line_size)
    {

        Fail(414); // URI Too Long
        return false;
    }
    bool ret = ParseHttpLine(line);
    if (ret == false)
    {
        return false;
    }
    // 首行处理完毕，进入头部处理
    _recv_status = RECV_HTTP_HEAD;
    return true;
}

bool Httpcontext::RecvHttpHead(Buffer *buff, bool &isChunked)
{
    if (_recv_status != RECV_HTTP_HEAD)
    {
        return false;
    }
    while (1)
    {
        if (nowBytes > max_header_bytes)
        {
            ERR_LOG("Httpcontext::RecvHttpHead: now handle header byte[%lu] is out of max bytes", nowBytes);
            Fail(431);
            return false;
        }
        std::string line = buff->Getline();
        if (line.empty())
        {
            const size_t remainBytes = buff->ReadAbleSize();
            if (remainBytes > max_header_bytes - nowBytes || remainBytes > max_line_size)
            {
                ERR_LOG("Httpcontext::RecvHttpHead: Whilst processing a line, no CRLF has been received after a considerable delay, and the data in the buffer has exceeded the limit");
                Fail(431); // bad request
                return false;
            }
            return true;
        }
        if (line.size() > max_header_bytes - nowBytes)
        {
            ERR_LOG("Httpcontext::RecvHttpHead: the line exceed max limit expect[%lu],now[%lu]", line.size(), max_header_bytes);
            Fail(431);
            return false;
        }
        nowBytes += line.size();
        if (line.size() > max_line_size) // 数据太长处理不了
        {
            Fail(431); // URI Too Long
            return false;
        }
        if (line == "\n" || line == "\r\n") // 读到空行，头部结束
        {
            break;
        }
        if (nowCount >= max_header_count)
        {
            ERR_LOG("Httpcontext::RecvHttpHead: now handle header count[%lu] is out of max count", nowCount);
            Fail(431);
            return false;
        }
        bool ret = ParseHttpHead(line);
        if (ret == false)
        {
            return false;
        }
        nowCount++;
    }
    bodyHandleMethods res;
    res = _request.getBodyHandleMethod();
    if (res == bodyHandleMethods::CONFLICT)
    {
        ERR_LOG("Httpcontext::RecvHttpHead: the both of TE and CL exist at the same time");
        Fail(400);
        return false;
    }
    else if (res == bodyHandleMethods::CHUNKED)
    {
        DBG_LOG("Httpcontext::RecvHttpHead: open chunked transfer encoding");
        isChunked = true;
    }
    else if (res == bodyHandleMethods::UNSUPPORTED)
    {
        ERR_LOG("Httpcontext::RecvHttpHead: we server no support this encoding method");
        Fail(501);
        return false;
    }
    _recv_status = RECV_HTTP_BODY;
    return true;
}
bool Httpcontext::handleChunkLen(Buffer *buf)
{
    if (chunkBobyStatus != chunkStatus::HANDLE_LEN || buf == nullptr)
    {
        ERR_LOG("Httpcontext::handleChunkLen: essential condition no enough");
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    std::string val = buf->Getline();
    if (val.empty())
    {
        if (buf->ReadAbleSize() > max_chunk_len)
        {
            ERR_LOG("Httpcontext::handleChunkLen: chunk len so long");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        DBG_LOG("Httpcontext::handleChunkLen: buffer data not enough to read");
        chunkHandleType = chunkType::NEEDMORE;
        return true;
    }

    if (!val.ends_with("\r\n"))
    {
        ERR_LOG("Httpcontext::handleChunkLen: invalid request");
        Fail(400);
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    if (val.size() > max_comp_chunk_len)
    {
        ERR_LOG("");
        Fail(400);
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    std::string_view line = Util::findTheValidSubstr(val);
    size_t size = max_size_len;
    auto [ptr, ec] = std::from_chars(line.data(), line.data() + line.size(), size, 16);
    if (ec != std::errc{} || ptr != line.data() + line.size())
    {
        ERR_LOG("Httpcontext::handleChunkLen: parse chunk body fail");
        Fail(400);
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    if (size == 0)
    {
        chunkLen = 0;
        chunkBobyStatus = chunkStatus::HANDLE_TRAILERS;
        return true;
    }
    if (size > max_size_len)
    {
        ERR_LOG("Httpcontext::handleChunkLen: invalid chunk length");
        Fail(400);
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    chunkLen = size;
    if (chunkLen > max_body_size - _request._body.size())
    {
        ERR_LOG("Httpcontext::handleChunkLen: excceed the limit size of body");
        chunkHandleType = chunkType::ERROR;
        Fail(413);
        return false;
    }
    chunkBobyStatus = chunkStatus::HANDLE_DATA;
    return true;
}

bool Httpcontext::handleChunkData(Buffer *buf)
{
    if (chunkBobyStatus != chunkStatus::HANDLE_DATA || buf == nullptr)
    {
        ERR_LOG("Httpcontext::handleChunkData: essential condition no enough");
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    if (buf->ReadAbleSize() < chunkLen)
    {
        DBG_LOG("Httpcontext::handleChunkData: buffer data no enough to read");
        chunkHandleType = chunkType::NEEDMORE;
        return true;
    }
    const size_t realLen = std::min<size_t>(buf->ReadAbleSize(), chunkLen);
    chunkLen -= realLen;
    _request._body.append(buf->ReadAsstring(realLen));
    if (chunkLen == 0)
    {
        DBG_LOG("Httpcontext::handleChunkData: waitCRLF");
        chunkBobyStatus = chunkStatus::HANDLE_DATA_CRLF;
        return true;
    }
    return true;
}
bool Httpcontext::handleChunkCRLF(Buffer *buf)
{
    if (chunkBobyStatus != chunkStatus::HANDLE_DATA_CRLF || buf == nullptr)
    {
        ERR_LOG("Httpcontext::handleChunkCRLF: essential condition no enough");
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    if (buf->ReadAbleSize() < 2)
    {
        DBG_LOG("Httpcontext::handleChunkCRLF: waitCRLF");
        chunkHandleType = chunkType::NEEDMORE;
        return true;
    }
    std::string val = buf->ReadAsstring(2);
    if (val != "\r\n")
    {
        ERR_LOG("Httpcontext::handleChunkCRLF: invalid data in this status,data shoudle be CRLF");
        chunkBobyStatus = chunkStatus::HANDLE_LEN;
        chunkHandleType = chunkType::ERROR;
        Fail(400);
        return false;
    }
    chunkBobyStatus = chunkStatus::HANDLE_LEN;
    return true;
}
bool Httpcontext::handleChunkTrailers(Buffer *buf)
{
    if (chunkBobyStatus != chunkStatus::HANDLE_TRAILERS || buf == nullptr)
    {
        ERR_LOG("Httpcontext::handleChunkTrailers: essential condition no enough");
        chunkHandleType = chunkType::ERROR;
        return false;
    }
    std::string line;
    while (buf->ReadAbleSize())
    {
        if (trailerCount > max_trailer_count || trailerByte > max_byte_trailer)
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: excceed the max count of receive trailer");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        line = buf->Getline();
        if (line.empty())
        {
            if (buf->ReadAbleSize() > max_trailer_limit || buf->ReadAbleSize() > max_byte_trailer - trailerByte)
            {
                ERR_LOG("Httpcontext::handleChunkTrailers: excceed trailer limit");
                chunkHandleType = chunkType::ERROR;
                Fail(400);
                return false;
            }
            DBG_LOG("Httpcontext::handleChunkTrailers: wait more data to read");
            chunkHandleType = chunkType::NEEDMORE;
            return true;
        }
        if (line.size() > max_length_trailer)
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: exceed the max length of trailer");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        if (line.size() == 1 && line[0] == '\n')
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: invalid data");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        if (line.size() == 2 && line == "\r\n")
        {
            chunkBobyStatus = chunkStatus::HANDLE_OVER;
            return true;
        }
        if (line.back() == '\n' && line[line.size() - 2] != '\r')
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: invalid data");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        std::string_view val(line);
        val.remove_suffix(2);
        const auto res = val.find_first_of("\r\n");
        if (res != std::string::npos)
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: invalid data");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        const auto ret = val.find_first_of(":");
        if (ret == std::string::npos || ret == 0)
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: invalid data");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        std::string_view tail = val.substr(ret + 1, val.size() - ret - 1);
        std::string_view head = val.substr(0, ret);
        tail = Util::trimOwsOnBothEnd(tail);
        bool valid = true;
        bool fieldValValid = true;
        for (auto &e : head)
        {
            valid = isTrailerHeadInvalid(e);
            if (!valid)
                break;
        }
        fieldValValid = IsValidFieldValue(tail);
        if (!valid || !fieldValValid)
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: invalid data");
            chunkHandleType = chunkType::ERROR;
            Fail(400);
            return false;
        }
        if (max_byte_trailer - trailerByte < line.size())
        {
            ERR_LOG("Httpcontext::handleChunkTrailers: token is at limit");
            chunkHandleType = chunkType::ERROR;
            Fail(413);
            return false;
        }
        trailerCount++;
        trailerByte += line.size();
    }
    if (trailerByte < max_byte_trailer)
    {
        chunkHandleType = chunkType::NEEDMORE;
        return true;
    }
    chunkHandleType = chunkType::ERROR;
    Fail(400);
    return false;
}
bool Httpcontext::RecvHttpBody_chunk(Buffer *buff)
{
    if (_recv_status != RECV_HTTP_BODY)
    {
        ERR_LOG("Httpcontext::RecvHttpBody_chunk: the status of httpbody is error");
        return false;
    }
    chunkHandleType = chunkType::PROCESS;
    while (chunkHandleType == chunkType::PROCESS)
    {
        switch (chunkBobyStatus)
        {
        case chunkStatus::HANDLE_LEN:

            if (!handleChunkLen(buff))
            {
                ERR_LOG("Httpcontext::RecvHttpBody_chunk: handleChunkLen fail");
                return false;
            }
            break;
        case chunkStatus::HANDLE_DATA:
            if (!handleChunkData(buff))
            {
                ERR_LOG("Httpcontext::RecvHttpBody_chunk: handleChunkData fail");
                return false;
            }
            break;
        case chunkStatus::HANDLE_DATA_CRLF:
            if (!handleChunkCRLF(buff))
            {
                ERR_LOG("Httpcontext::RecvHttpBody_chunk: handleChunkCRLF fail");
                return false;
            }
            break;
        case chunkStatus::HANDLE_OVER:
            if (!handleChunkOver())
            {
                ERR_LOG("Httpcontext::RecvHttpBody_chunk: handleChunkOver fail invalid status");
                return false;
            }
            break;
        case chunkStatus::HANDLE_TRAILERS:
            if (!handleChunkTrailers(buff))
            {
                ERR_LOG("Httpcontext::RecvHttpBody_chunk: handleChunkTrailers fail");
                return false;
            }
            break;
        }
    }
    if (chunkHandleType == chunkType::ERROR)
    {
        ERR_LOG("Httpcontext::RecvHttpBody_chunk: parse chunk body error");
        return false;
    }
    if (chunkHandleType == chunkType::NEEDMORE)
    {
        DBG_LOG("Httpcontext::RecvHttpBody_chunk : parse chunk body need more data");
        return true;
    }
    if (chunkHandleType == chunkType::DONE)
    {
        DBG_LOG("Httpcontext::RecvHttpBody_chunk: parse success");
        return true;
    }
    return false;
}
bool Httpcontext::RecvHttpBody(Buffer *buff)
{
    if (_recv_status != RECV_HTTP_BODY)
    {
        return false;
    }
    // 获取正文长度
    size_t len = 0;
    int res = _request.ContentLength(&len);
    if (len == 0 && res == 0)
    {
        _recv_status = RECV_HTTP_OVER;
        return true;
    }

    if (res == 1)
    {
        Fail(400);
        return false;
    }

    if (res == -1)
    {
        Fail(413);
        return false;
    }

    if (len > max_body_size)
    {
        ERR_LOG("ContentLength is invalid:the value is exceed to max");
        Fail(413);
        return false;
    }
    // 获取实际需要读取的长度
    size_t real_len = len - _request._body.size();
    // 缓冲区内的数据很多，就读完
    if (buff->ReadAbleSize() >= real_len)
    {
        _request._body.append(buff->GetReadPos(), real_len);
        buff->MoveReadPos(real_len);
        _recv_status = RECV_HTTP_OVER;
        return true;
    }
    // 缓冲区的数据不满足需要读取的长度，就有多少读多少，等待下次
    _request._body.append(buff->GetReadPos(), buff->ReadAbleSize());
    buff->MoveReadPos(buff->ReadAbleSize());
    return true;
}

bool Httpcontext::ParseHttpLine(const std::string &line)
{ // 正则匹配
    std::smatch matches;
    static const std::regex e("(GET|POST|PUT|HEAD|DELETE) ([^?]*)(?:\\?(.*))? (HTTP/1\\.[01])(?:\n|\r\n)?", std::regex::icase);
    bool ret = std::regex_match(line, matches, e);
    if (ret == false)
    {
        ERR_LOG("Httpcontext::ParseHttpLine: match regex fail");
        Fail(400); // Bad Request
        return false;
    }
    _request._method = matches[1];                       // 请求方法
    _request._path = Util::UrlDecode(matches[2], false); // 请求路径
    if (!_request.SetVersion(matches[4].str()))          // 版本格式错误
    {
        ERR_LOG("Httpcontext::ParseHttpLine: parse HTTP version fail");
        Fail(400);
        return false;
    }
    // 提取查询字符串
    std::vector<std::string> query_string_arr;
    std::string query_str = matches[3];
    // 查询字符串的格式是key1=value1&key2=value2按&将其分割
    Util::Split(query_str, "&", &query_string_arr);
    // 针对各个子串 以 = 分割得到key和value 进行解码后插入
    for (auto &str : query_string_arr)
    {
        size_t pos = str.find("=");
        if (pos == std::string::npos)
        {
            ERR_LOG("Httpcontext::ParseHttpLine: set Param fail");
            Fail(400); // Bad Request
            return false;
        }
        std::string key = Util::UrlDecode(str.substr(0, pos), true);
        std::string value = Util::UrlDecode(str.substr(pos + 1), true);
        _request.SetParam(key, value);
    }
    return true;
}

bool Httpcontext::ParseHttpHead(std::string &head)
{
    // 末尾是\r或\n去掉
    if (head.back() == '\n')
    {
        head.pop_back();
    }
    if (head.back() == '\r')
    {
        head.pop_back();
    }
    size_t pos = head.find(":");
    if (pos == std::string::npos)
    {
        ERR_LOG("Httpcontext::ParseHttpHead: request header without split");
        Fail(400); // Bad Request
        return false;
    }
    std::string key = head.substr(0, pos);
    std::string value = head.substr(pos + 1);
    if (!_request.SetHeader(key, value))
    {
        ERR_LOG("Httpcontext::ParseHttpHead: insert a same value");
        Fail(400);
        return false;
    }
    return true;
}

void Httpcontext::RecvHttpRequest(Buffer *buff)
{
    switch (_recv_status)
    {
        // 不同状态处理不同的事，但不能break，因为处理完头部应该立刻跳转处理正文
    case RECV_HTTP_LINE:
        if (!RecvHttpLine(buff))
            return;
        if (_recv_status != RECV_HTTP_HEAD)
            return;
    case RECV_HTTP_HEAD:
        if (!RecvHttpHead(buff, isChunk))
            return;
        if (_recv_status != RECV_HTTP_BODY)
            return;
    case RECV_HTTP_BODY:
        if (!isChunk)
        {
            if (!RecvHttpBody(buff))
                ERR_LOG(" Httpcontext::RecvHttpRequest: recvhttpbody fail content-length error");
            return;
        }
        else
        {
            if (!RecvHttpBody_chunk(buff))
            {
                ERR_LOG(" Httpcontext::RecvHttpRequest: recvhttpbody fail transfer-encoding error");
                return;
            }
        }
        return;
    }
    return;
}
