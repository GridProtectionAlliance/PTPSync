/*-
 * Copyright (c) 2010-2011 Jan Breuer 
 * Copyright (c) 2009-2011 George V. Neville-Neil, Steven Kreuzer, 
 *                         Martin Burnicki, Gael Mace, Alexandre Van Kempen
 * Copyright (c) 2005-2008 Kendall Correll, Aidan Williams
 *
 * All Rights Reserved
 * 
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE AUTHORS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/**
 * @file   net_dep.c
 * @date   Tue Jun 6 16:17:49 2011
 *
 * @brief  Functions to interact with the network sockets and NIC driver.
 *
 *
 */

#include "../ptpd.h"

/**
 * Shutdown platform dependent network stuff
 *
 * @param netPath
 *
 * @return TRUE if successful
 */
Boolean
netShutdownWSA2(NetPath *netPath)
{
    if (netPath->wsaStarted) {
        if (netPath->eventSock != INVALID_SOCKET)
            closesocket(netPath->eventSock);
        if (netPath->generalSock != INVALID_SOCKET)
            closesocket(netPath->generalSock);
    }
    netPath->eventSock = netPath->generalSock = INVALID_SOCKET;
    if (netPath->eventHEvent) {
        WSACloseEvent(netPath->eventHEvent);
        netPath->eventHEvent = NULL;
    }
    if (netPath->generalHEvent) {
        WSACloseEvent(netPath->generalHEvent);
        netPath->generalHEvent = NULL;
    }
#if defined(TIMESTAMPING_PCAP)
    if (netPath->eventPcap) {
        pcap_close(netPath->eventPcap);
        netPath->eventPcap = NULL;
    }
#endif
    if (netPath->wsaStarted) {
        WSACleanup();
        netPath->wsaStarted = FALSE;
    }
    return TRUE;
}

/* Find the local network interface */
Boolean
netFindInterfaceWin32(NetPath * netPath, Octet * ifaceName, UInteger8 * communicationTechnology,
    Octet * uuid, struct in_addr * ifaceAddr)
{
    struct sockaddr_in * addr;

    Boolean result = FALSE;
    ULONG outBufLen = 0;
    PIP_ADAPTER_ADDRESSES pAddresses = NULL;
    PIP_ADAPTER_ADDRESSES pCurrAddresses = NULL;
    DWORD dwRetVal = 0;

    ULONG family = AF_INET; /* AF_INET, AF_INET6, AF_UNSPEC */
    ULONG flags = GAA_FLAG_INCLUDE_PREFIX;
    ULONG Iterations = 0;


    outBufLen = WORKING_BUFFER_SIZE;

    do {

        pAddresses = (IP_ADAPTER_ADDRESSES *) HeapAlloc(GetProcessHeap(), 0, (outBufLen));
        if (pAddresses == NULL) {
            PERROR("Memory allocation for IP_ADAPTER_ADDRESSES");
            return 0;
        }

        dwRetVal =
        GetAdaptersAddresses(family, flags, NULL, pAddresses, &outBufLen);

        if (dwRetVal == ERROR_BUFFER_OVERFLOW) {
            HeapFree(GetProcessHeap(), 0, pAddresses);
            pAddresses = NULL;
        } else {
            break;
        }

        Iterations++;

    } while ((dwRetVal == ERROR_BUFFER_OVERFLOW) && (Iterations < MAX_TRIES));

    if(NO_ERROR != dwRetVal) {
        SetLastError(dwRetVal);
        PERROR("GetAdaptersAddresses");
        if (pAddresses) HeapFree(GetProcessHeap(), 0, pAddresses);
        return FALSE;
    }

    /* walk array */
    for(pCurrAddresses = pAddresses; pCurrAddresses != NULL; pCurrAddresses = pCurrAddresses->Next) {
        if(pCurrAddresses->IfType != IF_TYPE_ETHERNET_CSMACD && pCurrAddresses->IfType != IF_TYPE_IEEE80211) {
            continue;
        }

        if (pCurrAddresses->OperStatus != IfOperStatusUp ||
            NULL == pCurrAddresses->FirstUnicastAddress) {
            continue;
        }

        addr = (struct sockaddr_in *)pCurrAddresses->FirstUnicastAddress->Address.lpSockaddr;

        /* there is no other way to get interface names
         * we must show available names to user */
        INFO("found interface: %s\t(%S)\n", pCurrAddresses->AdapterName, pCurrAddresses->Description);

        if ((0==strncmp(ifaceName, pCurrAddresses->AdapterName, strlen(pCurrAddresses->AdapterName)))) {
            DBG("Interface %s selected\n", pCurrAddresses->AdapterName);
            *communicationTechnology = PTP_ETHER;
            strncpy(ifaceName, pCurrAddresses->AdapterName, IFACE_NAME_LENGTH);
            memcpy(uuid, pCurrAddresses->PhysicalAddress, min(pCurrAddresses->PhysicalAddressLength, PTP_UUID_LENGTH));
            *ifaceAddr = addr->sin_addr;
            result = TRUE;
        }
    }

    if(pAddresses) {
        HeapFree(GetProcessHeap(), 0, pAddresses);
    }

    if (ifaceName[0] == 0) {
        INFO("\n\nno interface specified, add -b parameter:\n\n"
              "   -b {GUID}         bind PTP to network interface GUID\n"
              "\nuse -? option for help\n"
        );
        result = FALSE;
    }

    return result;
}

/**
 * start platform dependent network initialization
 *
 * @param netPath
 *
 * @return TRUE if successful
 */
Boolean
netInitWSA2(NetPath * netPath)
{
    WSADATA data;
    WORD version;
    int ret = 0;

    if (netPath->wsaStarted) return TRUE;
    netPath->eventSock = netPath->generalSock = INVALID_SOCKET;
    // Winsock 2 required
    version = (MAKEWORD(2, 2));
    ret = WSAStartup(version, &data);

    if(ret != 0)
    {
        ERROR("WSAStartup failed: %d\n", ret);
        return FALSE;
    }
    netPath->wsaStarted = TRUE;
    return TRUE;
}

#ifdef TIMESTAMPING_PCAP
Boolean
netInitPcap(NetPath * netPath, char * deviceName)
{
    char errbuf[PCAP_ERRBUF_SIZE];
    bpf_u_int32 NetMask = 0xffffff;
    struct bpf_program fcode;
    char tmpStr[101];

    snprintf(tmpStr, 100, "rpcap://\\Device\\NPF_%s", deviceName);
    if ( NULL == (netPath->eventPcap = pcap_open_live(tmpStr, PACKET_SIZE, 0, 20, errbuf))) {
        ERROR("Error opening PCAP\n");
        return FALSE;
    }

    if (0 != pcap_setnonblock(netPath->eventPcap, 1, errbuf)) {
        ERROR("pcap_setnonblock: %s\n", errbuf);
        return FALSE;
    }

    snprintf(tmpStr, 100, "udp dst port %d", PTP_EVENT_PORT);
    if(pcap_compile(netPath->eventPcap, &fcode, tmpStr, 1, NetMask) < 0) {
        ERROR("Error compiling PCAP filter: wrong syntax.\n");
        return FALSE;
    }

    if(pcap_setfilter(netPath->eventPcap, &fcode)<0) {
        ERROR("Error setting PCAP filter\n");
        return FALSE;
    }

    return TRUE;
}

/**
 * initialize timestamping on event socket
 *
 * @param netPath
 * @param rtOpts
 *
 * @return TRUE if successful
 */
Boolean
netInitTimestampsPcap(NetPath *netPath, RunTimeOpts * rtOpts)
{
#if defined(TIMESTAMPING_PCAP)
    if(!netInitPcap(netPath, rtOpts->ifaceName)) {
        ERROR("failed to initialize PCAP\n");
        return FALSE;
    }
    DBG("using PCAP as timestamping method\n");
#endif

    return TRUE;
}


#endif

/**
 * Check if data have been received
 *
 * @param timeout
 * @param netPath
 *
 * @return result > 0: some message has been recieved,
 * result = 0: timeout or external interrupt (SIG_ALRM)
 * result < 0: error occured
 */
int
netSelectWSA2(TimeInternal *timeout, NetPath *netPath)
{
    int ret;
    fd_set readers;
    struct timeval tv;
    /* Never wait forever: service monotonic timers and the listening retry
     * even if Windows loses a socket notification or multicast traffic. */
    uint64_t usec = 200000;
    if (timeout && timeout->seconds >= 0 && timeout->nanoseconds >= 0) {
        uint64_t requested = (uint64_t)timeout->seconds * 1000000ULL + timeout->nanoseconds / 1000;
        if (requested < usec) usec = requested;
    }
    if (!netPath->wsaStarted || netPath->eventSock == INVALID_SOCKET ||
        netPath->generalSock == INVALID_SOCKET) {
        ERROR("PTP socket pair unavailable\n");
        return -1;
    }
    FD_ZERO(&readers);
    FD_SET(netPath->eventSock, &readers);
    FD_SET(netPath->generalSock, &readers);
    tv.tv_sec = (long)(usec / 1000000);
    tv.tv_usec = (long)(usec % 1000000);
    ret = select(0, &readers, NULL, NULL, &tv);
    if (ret == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err == WSAEINTR) return 0;
        ERROR("PTP socket select failed: WSA %d\n", err);
        return -1;
    }
#if defined(TIMESTAMPING_PCAP)
    if (ret == 0 && netPath->eventPcap &&
        WaitForSingleObject(pcap_getevent(netPath->eventPcap), 0) == WAIT_OBJECT_0)
        return 1;
#endif
    return ret;
}

#if defined(TIMESTAMPING_PCAP)
ssize_t
netRecvEventPcap(Octet *buf, TimeInternal *time, NetPath * netPath)
{
    ssize_t ret;

    struct pcap_pkthdr *header;
    const u_char *pkt_data;
    int payload_offset;

    ret = pcap_next_ex( netPath->eventPcap, &header, &pkt_data);
    if(ret <= 0) {
        return ret;
    }

    if(NULL != time) {
        time->seconds = header->ts.tv_sec;
        time->nanoseconds = header->ts.tv_usec * 1000;
    }

    /* we should not test, if it is realy UDP packet, because of PCAP filter settings do it elsewhere */
    payload_offset = 14 /* ethernet */ + (pkt_data[14] & 0xf) * 4 /* IP */ + 8 /* UDP */;
    ret = header->len - payload_offset;

    memcpy(buf, pkt_data + payload_offset, ret);

    return ret;
}
#endif

/* Socket handles are made nonblocking during initialization. Windows errors
 * other than a harmless empty/interrupted receive must reach the state machine. */
static ssize_t
recvDatagramWSA2(SOCKET sock, Octet *buf)
{
    struct sockaddr_in addr;
    int addr_len = sizeof(addr);
    int ret = recvfrom(sock, buf, PACKET_SIZE, 0, (struct sockaddr *)&addr, &addr_len);
    if (ret == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAEINTR) return 0;
        ERROR("PTP UDP receive failed: WSA %d\n", err);
        return -1;
    }
    return ret;
}

ssize_t
netRecvEventWSA2(Octet *buf, TimeInternal *time, NetPath *netPath)
{
#if defined(TIMESTAMPING_GET_TIME)
    if (time) getTime(time);
#endif
    return recvDatagramWSA2(netPath->eventSock, buf);
}

/**
 *
 * store received data from network to "buf", timestamping
 * of general messages is not necessery
 *  * @param buf
 * @param time
 * @param netPath
 *
 * @return size of recieved packet
 */

ssize_t
netRecvGeneralWSA2(Octet *buf, NetPath *netPath)
{
    return recvDatagramWSA2(netPath->generalSock, buf);
}