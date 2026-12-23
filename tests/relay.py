"""Exercise the helper using in-memory UDP endpoints, without LAN traffic."""
from pathlib import Path
import ipaddress as ip
import sys, time
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from ShareRelay import Relay, MESSAGE, LINK, PORTS, PING, MAGIC, BROADCAST

class Sink:
    def __init__(self):
        self.events=[]
    def send(self,data):
        self.events.append(data)
    def sendto(self,data,dest):
        self.events.append((data,dest))

r=Relay(ip.IPv4Interface("192.168.1.50/24"),ip.IPv4Address("192.168.1.40"))
r.sockets={p:Sink() for p in (LINK,*PORTS)}
def make(addr,port,data):
    return MESSAGE.pack(MAGIC,int(addr),port,port)+data
peer=ip.IPv4Address("192.168.1.25")
r.from_lan(b'early',(str(peer),32770),32770)
assert not r.sockets[LINK].events
r.from_pi(PING)
assert r.sockets[LINK].events.pop()==PING
for p in PORTS:
    data=bytes(range(256))*36
    for addr in (peer,r.pi):
        r.from_lan(data,(str(addr),p),p)
        frame=r.sockets[LINK].events.pop()
        assert frame==make(addr,p,data)
        r.from_pi(frame)
        assert r.sockets[p].events.pop()==(data,(str(addr),p))
r.from_pi(make(BROADCAST,32770,b'discovery'))
assert r.sockets[32770].events.pop()==(b'discovery',('192.168.1.255',32770))
for bad in (r.local,r.net.network_address,r.net.broadcast_address,ip.IPv4Address("192.168.2.1")):
    r.from_lan(b'bad',(str(bad),49171),49171)
    r.from_pi(make(bad,49171,b'bad'))
r.from_pi(MESSAGE.pack(MAGIC,int(peer),49171,53)+b'bad')
r.from_pi(b'bad')
r.alive=time.monotonic()-1
r.from_pi(make(peer,32770,b'expired'))
r.from_lan(b'expired',(str(peer),32770),32770)
assert not any(s.events for s in r.sockets.values())
print("PASS relay host and LAN peers, broadcast address, blocked destinations and timeout")
