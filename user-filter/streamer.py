import socket
import json

HOST = 'localhost'
PORT = 6043


def send_event(stream_id, event_id, atts, att_types):
    event = {
            'stream_id'         :   stream_id   ,
            'event_id'          :   event_id    ,
            'attributes'        :   atts        ,
            'attributes_types'  :   att_types   ,
            }
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect((HOST, PORT))
        b = json.dumps(event).encode()
        s.sendall(len(b).to_bytes(4))
        s.sendall(b)
    finally:
        s.close()


