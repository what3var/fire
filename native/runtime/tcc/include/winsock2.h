/* fire: Winsock 2 for TinyCC on Windows. tcc 0.9.27 for Windows brings only a small part of the Windows headers - no winsock2.h, no ws2tcpip.h, no
 * ws2_32.def. forge puts this folder on the include path of a tcc whose own include folder has no winsock2.h (and ../lib, with ws2_32.def, on its library
 * path when its lib folder has no ws2_32.def), so the sockets of the runtime (fire_rt.h: the poller of `__fd_wait`; fire_debug.h: the debug agent) and of
 * the net package (fire_net_sockets.h) compile and link with it. What is here is what they use, as the Windows SDK declares it: the types with the
 * layout of the SDK (WSADATA differs between 32 and 64 bits), the constants with its values, the functions of ws2_32.dll with WSAAPI (__stdcall).
 * With every other compiler - and a tcc that has its own winsock2.h - this file is not on the include path at all. */
#ifndef _WINSOCK2API_
#define _WINSOCK2API_
#define _WINSOCKAPI_   /* (no winsock.h after this one) */

#ifndef _WIN32
#error "winsock2.h of fire's TinyCC folder: Windows only"
#endif

#include <windows.h>
#include <stddef.h>

#ifndef WSAAPI
#define WSAAPI __stdcall
#endif
#define FIRE_WSA_IMPORT __declspec(dllimport)

#ifndef _BSDTYPES_DEFINED
#define _BSDTYPES_DEFINED
typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned long u_long;
#endif

typedef UINT_PTR SOCKET;
typedef USHORT ADDRESS_FAMILY;
typedef int socklen_t;

#define INVALID_SOCKET (SOCKET)(~0)
#define SOCKET_ERROR (-1)

/* ---- the select() set ---- */
#ifndef FD_SETSIZE
#define FD_SETSIZE 64
#endif
typedef struct fd_set {
    u_int fd_count;
    SOCKET fd_array[FD_SETSIZE];
} fd_set;
FIRE_WSA_IMPORT int WSAAPI __WSAFDIsSet(SOCKET fd, fd_set* set);
#define FD_CLR(fd, set) do { \
        u_int fire_i_; \
        for (fire_i_ = 0; fire_i_ < ((fd_set*)(set))->fd_count; fire_i_++) { \
            if (((fd_set*)(set))->fd_array[fire_i_] == (SOCKET)(fd)) { \
                while (fire_i_ < ((fd_set*)(set))->fd_count - 1) { ((fd_set*)(set))->fd_array[fire_i_] = ((fd_set*)(set))->fd_array[fire_i_ + 1]; fire_i_++; } \
                ((fd_set*)(set))->fd_count--; \
                break; \
            } \
        } \
    } while (0)
#define FD_SET(fd, set) do { \
        u_int fire_i_; \
        for (fire_i_ = 0; fire_i_ < ((fd_set*)(set))->fd_count; fire_i_++) if (((fd_set*)(set))->fd_array[fire_i_] == (SOCKET)(fd)) break; \
        if (fire_i_ == ((fd_set*)(set))->fd_count && ((fd_set*)(set))->fd_count < FD_SETSIZE) { \
            ((fd_set*)(set))->fd_array[fire_i_] = (SOCKET)(fd); \
            ((fd_set*)(set))->fd_count++; \
        } \
    } while (0)
#define FD_ZERO(set) (((fd_set*)(set))->fd_count = 0)
#define FD_ISSET(fd, set) __WSAFDIsSet((SOCKET)(fd), (fd_set*)(set))

#ifndef _TIMEVAL_DEFINED
#define _TIMEVAL_DEFINED
struct timeval {
    long tv_sec;
    long tv_usec;
};
#endif

/* ---- ioctlsocket ---- */
#define IOCPARM_MASK 0x7f
#define IOC_VOID 0x20000000
#define IOC_OUT 0x40000000
#define IOC_IN 0x80000000
#define IOC_INOUT (IOC_IN | IOC_OUT)
#define _IO(x, y) (IOC_VOID | ((x) << 8) | (y))
#define _IOR(x, y, t) (IOC_OUT | (((long)sizeof(t) & IOCPARM_MASK) << 16) | ((x) << 8) | (y))
#define _IOW(x, y, t) (IOC_IN | (((long)sizeof(t) & IOCPARM_MASK) << 16) | ((x) << 8) | (y))
#define FIONREAD _IOR('f', 127, u_long)
#define FIONBIO _IOW('f', 126, u_long)
#define FIOASYNC _IOW('f', 125, u_long)

/* ---- addresses ---- */
typedef struct in_addr {
    union {
        struct { UCHAR s_b1, s_b2, s_b3, s_b4; } S_un_b;
        struct { USHORT s_w1, s_w2; } S_un_w;
        ULONG S_addr;
    } S_un;
} IN_ADDR, *PIN_ADDR, *LPIN_ADDR;
#define s_addr S_un.S_addr
#define s_host S_un.S_un_b.s_b2
#define s_net S_un.S_un_b.s_b1
#define s_imp S_un.S_un_w.s_w2
#define s_impno S_un.S_un_b.s_b4
#define s_lh S_un.S_un_b.s_b3

typedef struct in6_addr {
    union {
        UCHAR Byte[16];
        USHORT Word[8];
    } u;
} IN6_ADDR, *PIN6_ADDR, *LPIN6_ADDR;
#define in_addr6 in6_addr
#define _S6_un u
#define _S6_u8 Byte
#define s6_addr _S6_un._S6_u8
#define s6_bytes u.Byte
#define s6_words u.Word

typedef struct sockaddr {
    ADDRESS_FAMILY sa_family;
    CHAR sa_data[14];
} SOCKADDR, *PSOCKADDR, *LPSOCKADDR;

typedef struct sockaddr_in {
    ADDRESS_FAMILY sin_family;
    USHORT sin_port;
    IN_ADDR sin_addr;
    CHAR sin_zero[8];
} SOCKADDR_IN, *PSOCKADDR_IN, *LPSOCKADDR_IN;

typedef struct sockaddr_in6 {
    ADDRESS_FAMILY sin6_family;
    USHORT sin6_port;
    ULONG sin6_flowinfo;
    IN6_ADDR sin6_addr;
    ULONG sin6_scope_id;   /* (the SDK: a union with SCOPE_ID, which is a ULONG as well) */
} SOCKADDR_IN6, *PSOCKADDR_IN6, *LPSOCKADDR_IN6;

#define _SS_MAXSIZE 128
#define _SS_ALIGNSIZE (sizeof(long long))
#define _SS_PAD1SIZE (_SS_ALIGNSIZE - sizeof(USHORT))
#define _SS_PAD2SIZE (_SS_MAXSIZE - (sizeof(USHORT) + _SS_PAD1SIZE + _SS_ALIGNSIZE))
typedef struct sockaddr_storage {
    ADDRESS_FAMILY ss_family;
    CHAR __ss_pad1[_SS_PAD1SIZE];
    long long __ss_align;
    CHAR __ss_pad2[_SS_PAD2SIZE];
} SOCKADDR_STORAGE, *PSOCKADDR_STORAGE, *LPSOCKADDR_STORAGE;

/* (the SDK has in6addr_any and in6addr_loopback as data of the import library ws2_32.lib, not of the DLL: here they are constants of the file) */
static const struct in6_addr fire_tcc_in6addr_any = { { { 0 } } };
static const struct in6_addr fire_tcc_in6addr_loopback = { { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 } } };
#define in6addr_any fire_tcc_in6addr_any
#define in6addr_loopback fire_tcc_in6addr_loopback
#define IN6ADDR_ANY_INIT { { { 0 } } }
#define IN6ADDR_LOOPBACK_INIT { { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 } } }

#define INADDR_ANY (ULONG)0x00000000
#define INADDR_LOOPBACK 0x7f000001
#define INADDR_BROADCAST (ULONG)0xffffffff
#define INADDR_NONE 0xffffffff
#define INET_ADDRSTRLEN 22
#define INET6_ADDRSTRLEN 65

/* ---- families, types, protocols, options ---- */
#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 23
#define PF_UNSPEC AF_UNSPEC
#define PF_INET AF_INET
#define PF_INET6 AF_INET6

#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3

#define IPPROTO_IP 0
#define IPPROTO_ICMP 1
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define IPPROTO_IPV6 41

#define SOL_SOCKET 0xffff
#define SO_DEBUG 0x0001
#define SO_ACCEPTCONN 0x0002
#define SO_REUSEADDR 0x0004
#define SO_KEEPALIVE 0x0008
#define SO_DONTROUTE 0x0010
#define SO_BROADCAST 0x0020
#define SO_LINGER 0x0080
#define SO_OOBINLINE 0x0100
#define SO_DONTLINGER (int)(~SO_LINGER)
#define SO_EXCLUSIVEADDRUSE ((int)(~SO_REUSEADDR))
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_SNDLOWAT 0x1003
#define SO_RCVLOWAT 0x1004
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define SO_ERROR 0x1007
#define SO_TYPE 0x1008

#define TCP_NODELAY 0x0001
#define IP_TTL 4
#define IP_MULTICAST_IF 9
#define IP_MULTICAST_TTL 10
#define IP_MULTICAST_LOOP 11
#define IP_ADD_MEMBERSHIP 12
#define IP_DROP_MEMBERSHIP 13
#define IPV6_UNICAST_HOPS 4
#define IPV6_V6ONLY 27

#define SOMAXCONN 0x7fffffff
#define MSG_OOB 0x1
#define MSG_PEEK 0x2
#define MSG_DONTROUTE 0x4
#define MSG_WAITALL 0x8

#define SD_RECEIVE 0x00
#define SD_SEND 0x01
#define SD_BOTH 0x02

struct linger {
    u_short l_onoff;
    u_short l_linger;
};

struct hostent {
    char* h_name;
    char** h_aliases;
    short h_addrtype;
    short h_length;
    char** h_addr_list;
};
#define h_addr h_addr_list[0]

/* ---- WSAStartup ---- */
#define WSADESCRIPTION_LEN 256
#define WSASYS_STATUS_LEN 128
typedef struct WSAData {
    WORD wVersion;
    WORD wHighVersion;
#if defined(_WIN64) || defined(__x86_64__)
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char* lpVendorInfo;
    char szDescription[WSADESCRIPTION_LEN + 1];
    char szSystemStatus[WSASYS_STATUS_LEN + 1];
#else
    char szDescription[WSADESCRIPTION_LEN + 1];
    char szSystemStatus[WSASYS_STATUS_LEN + 1];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char* lpVendorInfo;
#endif
} WSADATA, *LPWSADATA;

/* ---- WSAPoll ---- */
#define POLLRDNORM 0x0100
#define POLLRDBAND 0x0200
#define POLLIN (POLLRDNORM | POLLRDBAND)
#define POLLPRI 0x0400
#define POLLWRNORM 0x0010
#define POLLOUT (POLLWRNORM)
#define POLLWRBAND 0x0020
#define POLLERR 0x0001
#define POLLHUP 0x0002
#define POLLNVAL 0x0004
typedef struct pollfd {
    SOCKET fd;
    SHORT events;
    SHORT revents;
} WSAPOLLFD, *PWSAPOLLFD, *LPWSAPOLLFD;

/* ---- the error codes (WSAGetLastError) ---- */
#define WSABASEERR 10000
#define WSAEINTR (WSABASEERR + 4)
#define WSAEBADF (WSABASEERR + 9)
#define WSAEACCES (WSABASEERR + 13)
#define WSAEFAULT (WSABASEERR + 14)
#define WSAEINVAL (WSABASEERR + 22)
#define WSAEMFILE (WSABASEERR + 24)
#define WSAEWOULDBLOCK (WSABASEERR + 35)
#define WSAEINPROGRESS (WSABASEERR + 36)
#define WSAEALREADY (WSABASEERR + 37)
#define WSAENOTSOCK (WSABASEERR + 38)
#define WSAEDESTADDRREQ (WSABASEERR + 39)
#define WSAEMSGSIZE (WSABASEERR + 40)
#define WSAEPROTOTYPE (WSABASEERR + 41)
#define WSAENOPROTOOPT (WSABASEERR + 42)
#define WSAEPROTONOSUPPORT (WSABASEERR + 43)
#define WSAESOCKTNOSUPPORT (WSABASEERR + 44)
#define WSAEOPNOTSUPP (WSABASEERR + 45)
#define WSAEPFNOSUPPORT (WSABASEERR + 46)
#define WSAEAFNOSUPPORT (WSABASEERR + 47)
#define WSAEADDRINUSE (WSABASEERR + 48)
#define WSAEADDRNOTAVAIL (WSABASEERR + 49)
#define WSAENETDOWN (WSABASEERR + 50)
#define WSAENETUNREACH (WSABASEERR + 51)
#define WSAENETRESET (WSABASEERR + 52)
#define WSAECONNABORTED (WSABASEERR + 53)
#define WSAECONNRESET (WSABASEERR + 54)
#define WSAENOBUFS (WSABASEERR + 55)
#define WSAEISCONN (WSABASEERR + 56)
#define WSAENOTCONN (WSABASEERR + 57)
#define WSAESHUTDOWN (WSABASEERR + 58)
#define WSAETOOMANYREFS (WSABASEERR + 59)
#define WSAETIMEDOUT (WSABASEERR + 60)
#define WSAECONNREFUSED (WSABASEERR + 61)
#define WSAELOOP (WSABASEERR + 62)
#define WSAENAMETOOLONG (WSABASEERR + 63)
#define WSAEHOSTDOWN (WSABASEERR + 64)
#define WSAEHOSTUNREACH (WSABASEERR + 65)
#define WSAENOTEMPTY (WSABASEERR + 66)
#define WSAEPROCLIM (WSABASEERR + 67)
#define WSAEUSERS (WSABASEERR + 68)
#define WSAEDQUOT (WSABASEERR + 69)
#define WSAESTALE (WSABASEERR + 70)
#define WSAEREMOTE (WSABASEERR + 71)
#define WSASYSNOTREADY (WSABASEERR + 91)
#define WSAVERNOTSUPPORTED (WSABASEERR + 92)
#define WSANOTINITIALISED (WSABASEERR + 93)
#define WSAEDISCON (WSABASEERR + 101)
#define WSATYPE_NOT_FOUND (WSABASEERR + 109)
#define WSAHOST_NOT_FOUND (WSABASEERR + 1001)
#define WSATRY_AGAIN (WSABASEERR + 1002)
#define WSANO_RECOVERY (WSABASEERR + 1003)
#define WSANO_DATA (WSABASEERR + 1004)

/* ---- the functions of ws2_32.dll ---- */
FIRE_WSA_IMPORT SOCKET WSAAPI accept(SOCKET s, struct sockaddr* addr, int* addrlen);
FIRE_WSA_IMPORT int WSAAPI bind(SOCKET s, const struct sockaddr* name, int namelen);
FIRE_WSA_IMPORT int WSAAPI closesocket(SOCKET s);
FIRE_WSA_IMPORT int WSAAPI connect(SOCKET s, const struct sockaddr* name, int namelen);
FIRE_WSA_IMPORT int WSAAPI ioctlsocket(SOCKET s, long cmd, u_long* argp);
FIRE_WSA_IMPORT int WSAAPI getpeername(SOCKET s, struct sockaddr* name, int* namelen);
FIRE_WSA_IMPORT int WSAAPI getsockname(SOCKET s, struct sockaddr* name, int* namelen);
FIRE_WSA_IMPORT int WSAAPI getsockopt(SOCKET s, int level, int optname, char* optval, int* optlen);
FIRE_WSA_IMPORT u_long WSAAPI htonl(u_long hostlong);
FIRE_WSA_IMPORT u_short WSAAPI htons(u_short hostshort);
FIRE_WSA_IMPORT unsigned long WSAAPI inet_addr(const char* cp);
FIRE_WSA_IMPORT char* WSAAPI inet_ntoa(struct in_addr in);
FIRE_WSA_IMPORT int WSAAPI listen(SOCKET s, int backlog);
FIRE_WSA_IMPORT u_long WSAAPI ntohl(u_long netlong);
FIRE_WSA_IMPORT u_short WSAAPI ntohs(u_short netshort);
FIRE_WSA_IMPORT int WSAAPI recv(SOCKET s, char* buf, int len, int flags);
FIRE_WSA_IMPORT int WSAAPI recvfrom(SOCKET s, char* buf, int len, int flags, struct sockaddr* from, int* fromlen);
FIRE_WSA_IMPORT int WSAAPI select(int nfds, fd_set* readfds, fd_set* writefds, fd_set* exceptfds, const struct timeval* timeout);
FIRE_WSA_IMPORT int WSAAPI send(SOCKET s, const char* buf, int len, int flags);
FIRE_WSA_IMPORT int WSAAPI sendto(SOCKET s, const char* buf, int len, int flags, const struct sockaddr* to, int tolen);
FIRE_WSA_IMPORT int WSAAPI setsockopt(SOCKET s, int level, int optname, const char* optval, int optlen);
FIRE_WSA_IMPORT int WSAAPI shutdown(SOCKET s, int how);
FIRE_WSA_IMPORT SOCKET WSAAPI socket(int af, int type, int protocol);
FIRE_WSA_IMPORT struct hostent* WSAAPI gethostbyname(const char* name);
FIRE_WSA_IMPORT int WSAAPI gethostname(char* name, int namelen);
FIRE_WSA_IMPORT int WSAAPI WSAStartup(WORD wVersionRequested, LPWSADATA lpWSAData);
FIRE_WSA_IMPORT int WSAAPI WSACleanup(void);
FIRE_WSA_IMPORT void WSAAPI WSASetLastError(int iError);
FIRE_WSA_IMPORT int WSAAPI WSAGetLastError(void);
FIRE_WSA_IMPORT int WSAAPI WSAPoll(LPWSAPOLLFD fdArray, ULONG fds, INT timeout);

/* ---- ws2tcpip.h: names and addresses ---- */
typedef struct addrinfo {
    int ai_flags;
    int ai_family;
    int ai_socktype;
    int ai_protocol;
    size_t ai_addrlen;
    char* ai_canonname;
    struct sockaddr* ai_addr;
    struct addrinfo* ai_next;
} ADDRINFOA, *PADDRINFOA;

#define AI_PASSIVE 0x00000001
#define AI_CANONNAME 0x00000002
#define AI_NUMERICHOST 0x00000004
#define AI_NUMERICSERV 0x00000008
#define AI_ADDRCONFIG 0x00000400
#define AI_V4MAPPED 0x00000800

#define NI_NOFQDN 0x01
#define NI_NUMERICHOST 0x02
#define NI_NAMEREQD 0x04
#define NI_NUMERICSERV 0x08
#define NI_DGRAM 0x10
#define NI_MAXHOST 1025
#define NI_MAXSERV 32

#define EAI_AGAIN WSATRY_AGAIN
#define EAI_BADFLAGS WSAEINVAL
#define EAI_FAIL WSANO_RECOVERY
#define EAI_FAMILY WSAEAFNOSUPPORT
#define EAI_MEMORY 8   /* (WSA_NOT_ENOUGH_MEMORY) */
#define EAI_NONAME WSAHOST_NOT_FOUND
#define EAI_SERVICE WSATYPE_NOT_FOUND
#define EAI_SOCKTYPE WSAESOCKTNOSUPPORT
#define EAI_NODATA 11004   /* (WSANO_DATA) */

FIRE_WSA_IMPORT int WSAAPI getaddrinfo(const char* nodename, const char* servname, const struct addrinfo* hints, struct addrinfo** res);
FIRE_WSA_IMPORT void WSAAPI freeaddrinfo(struct addrinfo* ai);
FIRE_WSA_IMPORT int WSAAPI getnameinfo(const struct sockaddr* sa, socklen_t salen, char* host, DWORD hostlen, char* serv, DWORD servlen, int flags);
FIRE_WSA_IMPORT INT WSAAPI inet_pton(INT Family, const char* pszAddrString, PVOID pAddrBuf);
FIRE_WSA_IMPORT const char* WSAAPI inet_ntop(INT Family, const VOID* pAddr, char* pStringBuf, size_t StringBufSize);

#endif
