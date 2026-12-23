#!/usr/bin/env python3
"""假的 Claude／Gemini／OpenAI 相容 API，用來測試各種狀況。用法：mock_api.py 埠 模式"""
import os, re, sys, json, time, http.server, socketserver
MODE = sys.argv[2] if len(sys.argv) > 2 else 'ok'
LOG = open('/tmp/mock.log', 'w', buffering=1)
n = 0
FIX = [("I has recieve you're email", 'I received your email'), ('has recieve', 'has received'), ('reply it', 'reply to it'), ('need to discussed', 'need to discuss'), ('custumer', 'customer'), ('friday', 'Friday'), ('very like', 'really like'), ('a apple', 'an apple'), ('informations', 'information'), ('i am verrr good boy', 'I am a very good boy')]
def english(users):                  # 模擬英文校對：只換固定幾個錯。users＝這次對話裡所有使用者的訊息
    again = '<1>' not in users[-1]; u = users[-2] if again else users[-1]
    parts = re.findall(r'<(\d+)>(.*?)</\1>', u, re.S)
    if MODE == 'demo': return '<1>I really like this idea. Could you send me the information?</1>\n<zh>我很喜歡這個想法。可以請你把資料寄給我嗎？</zh>'
    if MODE == 'cut': return '<1>' + parts[0][1][:5]
    o = ''
    for i, t in parts:
        if not (MODE == 'stubborn' or (MODE == 'lazy' and not again)):
            for a, b in FIX: t = t.replace(a, b)
        if MODE == 'touchzh': t = '我們要' + t
        o += f'<{i}>{t}</{i}>\n'
    return o + '<zh>這是中文意思。</zh>'
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def reply(self, code, body, ct='application/json', extra=None):
        b = body.encode(); self.send_response(code); self.send_header('Content-Type', ct); self.send_header('Content-Length', str(len(b)))
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(b)
    def do_GET(self): LOG.write(f'GET {self.path}\n'); self.reply(200, '{"data":[]}')
    def chunk(self, s): b = s.encode(); self.wfile.write(b'%x\r\n%s\r\n' % (len(b), b)); self.wfile.flush()
    def do_POST(self):
        global n; n += 1
        body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        kind = 'claude' if self.path == '/v1/messages' else 'gemini' if 'streamGenerateContent' in self.path else 'openai'
        user = body['messages'][-1]['content'] if kind != 'gemini' else body['contents'][-1]['parts'][0]['text']
        LOG.write(json.dumps({'n': n, 't': time.time(), 'kind': kind, 'path': self.path, 'key': self.headers.get('x-api-key') or self.headers.get('x-goog-api-key'), 'thinking': body.get('thinking'), 'effort': body.get('output_config'), 'user': user}, ensure_ascii=False) + '\n')
        en = 'proofreader' in json.dumps(body, ensure_ascii=False)
        if kind == 'claude' and (self.headers.get('anthropic-version') != '2023-06-01' or body.get('thinking') != (None if en else {'type': 'disabled'}) or (en and body['max_tokens'] < 2000) or 'temperature' in body): return self.reply(400, '{"type":"error","error":{"type":"invalid_request_error","message":"bad params"}}')
        if MODE == '429': return self.reply(429, '{"type":"error","error":{"type":"rate_limit_error","message":"rate limited"}}', extra={'retry-after': '3'})
        if MODE == '401': return self.reply(401, '{"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}}')
        if MODE == 'hang': time.sleep(20); return
        if MODE == 'junk': return self.reply(200, 'event: x\ndata: {{{not json\n\ndata: \x01\x02\n\n', 'text/event-stream')
        sys_ = (body.get('system') or (body.get('systemInstruction') or {}).get('parts', [{}])[0].get('text') or body['messages'][0]['content']) if True else ''
        cur = user.split('目前選字：')[-1]
        fixed = cur.replace('我在考慮', '我再考慮'); nxt = '一下，晚點給你答案' if fixed == '我再考慮' else ('' if fixed.startswith('我再考慮') else '，謝謝你')
        if MODE == 'punct': fixed = fixed[:-1].replace('？', '，') + fixed[-1:]; fixed = fixed[:-1] + '！' if fixed.endswith('，') else fixed
        if MODE == 'rewrite': fixed, nxt = '完全不同的句子內容', '亂寫'
        self.send_response(200); self.send_header('Content-Type', 'text/event-stream'); self.send_header('Transfer-Encoding', 'chunked'); self.send_header('anthropic-ratelimit-requests-limit', os.environ.get('LIMIT', '50')); self.end_headers()
        time.sleep(0.5); parts = [fixed[:2], fixed[2:] + '\n', nxt[:3], nxt[3:]]
        if en: us = [m['content'] for m in body['messages'] if m['role'] == 'user'] if kind != 'gemini' else [m['parts'][0]['text'] for m in body['contents'] if m['role'] == 'user']; e = english(us); parts = [e[:4], e[4:9], e[9:20], e[20:]]
        try:
            if kind == 'claude':
                self.chunk('event: message_start\ndata: ' + json.dumps({'type': 'message_start', 'message': {'usage': {'input_tokens': 640, 'output_tokens': 1}}}) + '\n\n')
                for p in parts: self.chunk('event: content_block_delta\ndata: ' + json.dumps({'type': 'content_block_delta', 'index': 0, 'delta': {'type': 'text_delta', 'text': p}}, ensure_ascii=MODE != 'utf8') + '\n\n'); time.sleep(0.04)
                self.chunk('event: message_delta\ndata: ' + json.dumps({'type': 'message_delta', 'delta': {'stop_reason': 'end_turn'}, 'usage': {'output_tokens': 24}}) + '\n\nevent: message_stop\ndata: {"type":"message_stop"}\n\n')
            elif kind == 'gemini':
                for i, p in enumerate(parts): self.chunk('data: ' + json.dumps({'candidates': [{'content': {'parts': [{'text': p}], 'role': 'model'}, **({'finishReason': 'STOP'} if i == 3 else {})}], 'usageMetadata': {'promptTokenCount': 600, 'candidatesTokenCount': 20}}) + '\r\n\r\n'); time.sleep(0.03)
            else:
                for p in parts: self.chunk('data: ' + json.dumps({'choices': [{'delta': {'content': p}}]}) + '\n\n')
                self.chunk('data: [DONE]\n\n')
            self.wfile.write(b'0\r\n\r\n')
        except OSError: pass
class S(socketserver.ThreadingMixIn, http.server.HTTPServer): daemon_threads = True; allow_reuse_address = True
S(('127.0.0.1', int(sys.argv[1])), H).serve_forever()
