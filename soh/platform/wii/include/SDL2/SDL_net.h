// Sustituto temporal de SDL2_net para Wii: devkitPro no empaqueta esa biblioteca.
//
// Solo declara lo que usa soh/Network. Todas las funciones fallan, asi que Crowd Control, Sail y
// Anchor compilan pero no conectan. Para tener red habria que implementarlas sobre las funciones
// net_* de libogc (o portar SDL2_net) y borrar este archivo.
#pragma once

#include <SDL2/SDL.h>

typedef struct {
    Uint32 host;
    Uint16 port;
} IPaddress;

typedef struct _TCPsocket* TCPsocket;
typedef struct _SDLNet_SocketSet* SDLNet_SocketSet;

static inline int SDLNet_Init(void) {
    return -1;
}

static inline void SDLNet_Quit(void) {
}

static inline const char* SDLNet_GetError(void) {
    return "SDL_net no esta disponible en Wii";
}

static inline int SDLNet_ResolveHost(IPaddress* address, const char* host, Uint16 port) {
    (void)address;
    (void)host;
    (void)port;
    return -1;
}

static inline TCPsocket SDLNet_TCP_Open(IPaddress* ip) {
    (void)ip;
    return NULL;
}

static inline int SDLNet_TCP_Send(TCPsocket sock, const void* data, int len) {
    (void)sock;
    (void)data;
    (void)len;
    return -1;
}

static inline int SDLNet_TCP_Recv(TCPsocket sock, void* data, int maxlen) {
    (void)sock;
    (void)data;
    (void)maxlen;
    return -1;
}

static inline void SDLNet_TCP_Close(TCPsocket sock) {
    (void)sock;
}

static inline SDLNet_SocketSet SDLNet_AllocSocketSet(int maxsockets) {
    (void)maxsockets;
    return NULL;
}

static inline void SDLNet_FreeSocketSet(SDLNet_SocketSet set) {
    (void)set;
}

static inline int SDLNet_TCP_AddSocket(SDLNet_SocketSet set, TCPsocket sock) {
    (void)set;
    (void)sock;
    return -1;
}

static inline int SDLNet_CheckSockets(SDLNet_SocketSet set, Uint32 timeout) {
    (void)set;
    (void)timeout;
    return -1;
}
