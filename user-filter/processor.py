import socket
import threading
import json

import pycer

HOST = ''
STREAM_PORT = 6043
CLIENT_PORT = 3405

CORE_HOST = "tcp://localhost"
CORE_CLIENT_PORT = 5000
CORE_STREAMER_PORT = 5001

STR_TO_PYCER_TYPE = {
        "int"           :   pycer.PyIntValue    ,
        "string"        :   pycer.PyStringValue ,
        "double"        :   pycer.PyDoubleValue ,
        "boolean"       :   pycer.PyBoolValue   ,
        "primary_time"  :   pycer.PyDateValue
        }

def process_and_send(stream_id, event_id, attributes, atts_types):
    global events_filters
    global pycer_streamer
    global master_lock
    master_lock.acquire()
    filters = events_filters.get(event_id)
    if filters is None:
        filters = []
    x_atts = []
    x_types = []
    for filter_func, filter_att in filters:
        x_atts.append(filter_func(attributes))
        x_types.append(filter_att)
    extended_atts = attributes + x_atts
    extended_atts_types =atts_types + x_types

    event = pycer.PyEvent(
            event_id,
            [ STR_TO_PYCER_TYPE[att_type](att) for (att, att_type) in zip(extended_atts, extended_atts_types)]
            )
    pycer_streamer.send_stream(stream_id, event)
    master_lock.release()
    return

def update_core(stream_name, event_name, filter_name, filter_type, filter_func):
    global master_lock
    global events_filters
    global pycer_client

    master_lock.acquire()
    declaration = f"UPDATE STREAM {stream_name} EVENT {event_name} ADD {{ @{filter_name}: {filter_type} }}"
    stream_info = pycer_client.declare_stream(declaration)
    event_id = None
    for event in stream_info.events_info:
        if event.name == event_name:
            event_id = event.id
    if event_id not in events_filters:
        events_filters[event_id] = []
    events_filters[event_id].append((filter_func, filter_type))
    master_lock.release()
    return

def listening_loop(listening_socket, conn_handler):
    threads = []
    try:
        listening_socket.listen()
        while True:
            conn, _ = listening_socket.accept()
            t = threading.Thread(target=conn_handler, args=(conn,))
            t.start()
    finally:
        listening_socket.close()
        for t in threads:
            t.join()

def payload_receiver(conn, size_len = 4):
    b = conn.recv(size_len)
    if len(b) < 1:
        return None
    while len(b) < size_len:
        new_b = conn.recv(size_len - len(b))
        if len(new_b) < 1:
            return None
        b = b + new_b
    payload_size = int.from_bytes(b)
    b = conn.recv(payload_size)
    if len(b) < 1:
        return None
    while len(b) < payload_size:
        new_b = conn.recv(payload_size - len(b))
        if len(new_b) < 1:
            return None
        b = b + new_b
    payload = json.loads(b)
    return payload

def stream_conn_handler(conn):
    try:
        while True:
            payload = payload_receiver(conn)
            if payload is None:
                break
            stream_id = payload.get('stream_id')
            if stream_id is None:
                break
            event_id = payload.get('event_id')
            if event_id is None:
                break
            attributes = payload.get('attributes')
            if attributes is None:
                break
            atts_types = payload.get('attributes_types')
            if atts_types is None:
                break
            process_and_send(stream_id, event_id, attributes, atts_types)
    finally:
        conn.close()

def client_conn_handler(conn):
    try:
        while True:
            payload = payload_receiver(conn)
            if payload is None:
                break
            stream_name = payload.get('stream_name')
            if stream_name is None:
                break
            event_name = payload.get('event_name')
            if event_name is None:
                break
            filter_name = payload.get('filter_name')
            if filter_name is None:
                break
            filter_type = payload.get('filter_type')
            if filter_type is None:
                break
            filter_def = payload.get('filter_definition')
            if filter_def is None:
                break
            filter_ctx = {}
            exec(filter_def, locals=filter_ctx)
            filter_func = filter_ctx.get(filter_name)
            if filter_func is None:
                break
            update_core(stream_name, event_name, filter_name, filter_type, filter_func)
    finally:
        conn.close()

try:
    master_lock     =   threading.Lock()
    events_filters  =   {}
    pycer_streamer  =   pycer.PyStreamer(CORE_HOST, CORE_STREAMER_PORT)
    pycer_client    =   pycer.PyClient(CORE_HOST, CORE_CLIENT_PORT)
    stream_socket   =   socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    client_socket   =   socket.socket(socket.AF_INET, socket.SOCK_STREAM)

    stream_socket.bind((HOST, STREAM_PORT))
    client_socket.bind((HOST, CLIENT_PORT))

    stream_thread = threading.Thread(target=listening_loop, args=(stream_socket, stream_conn_handler))
    stream_thread.start()

    listening_loop(client_socket, client_conn_handler)

    stream_thread.join()
except Exception as err:
    print(f"[Initial Setup](ERROR): {err}")
    stream_socket.close()
    client_socket.close()
    raise err
