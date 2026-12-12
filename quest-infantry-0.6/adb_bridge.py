"""Use SideQuest's existing authorized ADB server without changing its keys."""
import argparse, pathlib, socket, struct, time
def read(s,n):
    b=b''
    while len(b)<n:
        c=s.recv(n-len(b))
        if not c: raise EOFError('ADB closed connection')
        b+=c
    return b
def request(s,text):
    b=text.encode();s.sendall(f'{len(b):04x}'.encode()+b)
    status=read(s,4)
    if status!=b'OKAY':
        raise RuntimeError(read(s,int(read(s,4),16)).decode())
def connect():return socket.create_connection(('127.0.0.1',5037),30)
def devices():
    with connect() as s:
        request(s,'host:devices-l');return read(s,int(read(s,4),16)).decode()
def serial():
    supported={'quest_2','quest_pro','quest_3','quest_3s'}
    candidates=[]
    for line in devices().splitlines():
        fields=line.split()
        if len(fields)>1 and fields[1]=='device':
            model=next((f.removeprefix('model:') for f in fields if f.startswith('model:')),'')
            if model.casefold().removeprefix('meta_') in supported:
                candidates.append(fields[0])
    if len(candidates)!=1:raise RuntimeError('Connect exactly one authorized Meta Quest headset: '+devices())
    return candidates[0]
def transport():
    s=connect();request(s,'host:transport:'+serial());return s
def shell(command):
    with transport() as s:
        request(s,'shell:'+command); chunks=[]
        while b:=s.recv(65536):chunks.append(b)
        return b''.join(chunks).decode(errors='replace')
def push(source,destination):
    with transport() as s:
        request(s,'sync:'); b=(destination+',33206').encode()
        s.sendall(b'SEND'+struct.pack('<I',len(b))+b)
        with pathlib.Path(source).open('rb') as f:
            while b:=f.read(65536):s.sendall(b'DATA'+struct.pack('<I',len(b))+b)
        s.sendall(b'DONE'+struct.pack('<I',int(time.time())))
        status=read(s,4);n=struct.unpack('<I',read(s,4))[0]
        if status!=b'OKAY':raise RuntimeError(read(s,n).decode(errors='replace'))
        s.sendall(b'QUIT'+struct.pack('<I',0))

def pull(source,destination):
    with transport() as s:
        request(s,'sync:');b=source.encode();s.sendall(b'RECV'+struct.pack('<I',len(b))+b)
        with pathlib.Path(destination).open('wb') as f:
            while True:
                status=read(s,4);n=struct.unpack('<I',read(s,4))[0]
                if status==b'DONE':break
                if status!=b'DATA':raise RuntimeError(read(s,n).decode(errors='replace'))
                f.write(read(s,n))
        s.sendall(b'QUIT'+struct.pack('<I',0))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('action',choices=['devices','shell','push','pull']);p.add_argument('args',nargs='*');a=p.parse_args()
    if a.action=='devices':print(devices())
    elif a.action=='shell':print(shell(' '.join(a.args)))
    else:
        (push if a.action=='push' else pull)(*a.args);print('Copied',a.args[0],'to',a.args[1])
