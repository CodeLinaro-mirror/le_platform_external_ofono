/*
 * Copyright (c) 2017, The Linux Foundation. All rights reserved.

 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted (subject to the limitations in the
 * disclaimer below) provided that the following conditions are met:

 * * Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer.

 * * Redistributions in binary form must reproduce the above
 *   copyright notice, this list of conditions and the following
 *   disclaimer in the documentation and/or other materials provided
 *   with the distribution.

 * * Neither the name of The Linux Foundation nor the names of its
 *   contributors may be used to endorse or promote products derived
 *   from this software without specific prior written permission.

 * NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
 * GRANTED BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
 * HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 * GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 * IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <error.h>
#include <ofono/log.h>
#include <ofono/modem.h>
#include <ofono/gprs.h>
#include <ofono/gprs-context.h>
#include <plugins/qti.h>
#include "qtimodem.h"


enum state {
    STATE_IDLE,
    STATE_ENABLING,
    STATE_DISABLING,
    STATE_ACTIVE,
};

struct gprs_context_data {
    mmclient_nad_hndl_t nad_handle;
    mmclient_data_hndl_t data_handle;
    gint active_context;
    mmclient_call_params_t call_params;
    mmclient_call_info_t call_info;
    mmclient_call_end_reason_t ce;
    ofono_gprs_context_cb_t gprs_cb;
    void *cb_data;
    char modemPath[32];
    enum state state;

    int call_end_reason_permanent;
    int call_end_reason_throttled_time_in_sec;
    int data_handle_retries;
    int start_call_retries;
    int stop_call_retries;
    int get_call_info_retries;
    int get_call_disconnect_reason_retries;

    GSList* retry_data_list;
};

struct gprs_activate_primary_data {
    struct ofono_gprs_context *gc;
    const struct ofono_gprs_primary_context *ctx;
    ofono_gprs_context_cb_t cb;
    void *user_data;
};


struct gprs_deactivate_primary_data {
    struct ofono_gprs_context *gc;
    unsigned int cid;
    ofono_gprs_context_cb_t cb;
    void *user_data;
};

typedef gboolean (*qti_activate_primary_t)(gpointer data);

static GRecMutex lock;
static GHashTable* hash_gcd;

static gboolean qti_get_data_handler_delay(gpointer data);

static void qti_mmclient_release_data_handler(struct gprs_context_data *data);

static void set_context_disconnected(struct gprs_context_data *gcd)
{
    DBG("");

    gcd->state = STATE_IDLE;
    gcd->call_end_reason_permanent = 0;
    gcd->call_end_reason_throttled_time_in_sec = 0;

    qti_mmclient_release_data_handler(gcd);

    gcd->active_context = -1;
}


int gprs_context_set_ipv4_settings(struct ofono_gprs_context *gc, mmclient_addr_info_t* mmclient_addr)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    char ip[INET_ADDRSTRLEN];
    char mask[INET_ADDRSTRLEN];
    const char *dns[3];
    char *ipAddr = NULL;
    char gateway[INET_ADDRSTRLEN];
    uint32_t localIpAddr;

    localIpAddr = ntohl(mmclient_addr->iface_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ip, INET_ADDRSTRLEN);

    DBG("[%s] cid %u [mmclient_addr->iface_mask=%ul]", data->modemPath, data->active_context, mmclient_addr->iface_mask);
    localIpAddr = mmclient_addr->iface_mask;
    localIpAddr = 0xFFFFFFFF ^ (1 << 32 - localIpAddr) - 1;
    snprintf(mask, sizeof(mask), "%d.%d.%d.%d", (localIpAddr & 0xFF000000) >> 24,(localIpAddr & 0x00FF0000) >> 16, (localIpAddr & 0x0000FF00) >> 8, localIpAddr & 0xFF);

    ipAddr = alloca(INET_ADDRSTRLEN);

    localIpAddr = ntohl(mmclient_addr->dnsp_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ipAddr, INET_ADDRSTRLEN);
    dns[0] = ipAddr;

    ipAddr = alloca(INET_ADDRSTRLEN);
    localIpAddr = ntohl(mmclient_addr->dnss_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ipAddr, INET_ADDRSTRLEN);
    dns[1] = ipAddr;

    dns[2] = NULL;

    localIpAddr = ntohl(mmclient_addr->gtwy_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), gateway, INET_ADDRSTRLEN);

    DBG("[%s] cid %u [address=%s,mask=%s,dns1=%s,dns2=%s,gateways=%s]",
               data->modemPath, data->active_context, ip, mask, dns[0], dns[1], gateway);

    ofono_gprs_context_set_ipv4_gateway(gc, (const char *)gateway);
    ofono_gprs_context_set_ipv4_netmask(gc, (const char *)mask);
    ofono_gprs_context_set_ipv4_address(gc, (const char *)ip, TRUE);
    ofono_gprs_context_set_ipv4_dns_servers(gc, dns);

    return 0;
}

int gprs_context_set_ipv6_settings(struct ofono_gprs_context *gc, mmclient_addr_info_t* mmclient_addr)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    char ip[INET6_ADDRSTRLEN];
    const char *dns[3];
    char *ipAddr = NULL;
    char gateway[INET6_ADDRSTRLEN];

    inet_ntop(AF_INET6, mmclient_addr->iface_addr.addr.ipv6, ip, INET6_ADDRSTRLEN);

    ipAddr = alloca(INET6_ADDRSTRLEN);
    inet_ntop(AF_INET6, mmclient_addr->dnsp_addr.addr.ipv6, ipAddr, INET6_ADDRSTRLEN);
    dns[0] = ipAddr;

    ipAddr = alloca(INET6_ADDRSTRLEN);
    inet_ntop(AF_INET6, mmclient_addr->dnss_addr.addr.ipv6, ipAddr, INET6_ADDRSTRLEN);
    dns[1] = ipAddr;

    dns[2] = NULL;

    inet_ntop(AF_INET6, mmclient_addr->gtwy_addr.addr.ipv6, gateway, INET6_ADDRSTRLEN);

    DBG("[%s] cid %u [address=%s,dns1=%s,dns2=%s,gateways=%s]", data->modemPath,
            data->active_context, ip, dns[0], dns[1], gateway);

    ofono_gprs_context_set_ipv6_gateway(gc, (const char *)gateway);
    ofono_gprs_context_set_ipv6_address(gc, (const char *)ip);
    ofono_gprs_context_set_ipv6_dns_servers(gc, (const char **)dns);

    return 0;
}

static int to_mmclient_proto(int proto)
{
    switch (proto) {
    case OFONO_GPRS_PROTO_IP:
        return MMCLIENT_IP_FAMILY_V4;

    case OFONO_GPRS_PROTO_IPV6:
        return  MMCLIENT_IP_FAMILY_V6;

    case OFONO_GPRS_PROTO_IPV4V6:
        return  MMCLIENT_IP_FAMILY_V4V6;

    default:
        return -1;
    }

}

static int to_mmclient_auth_method(int auth_method)
{
    switch(auth_method) {
    case OFONO_GPRS_AUTH_METHOD_CHAP:
        return MMCLIENT_AUTH_PREF_CHAP;

    case OFONO_GPRS_AUTH_METHOD_PAP:
        return MMCLIENT_AUTH_PREF_PAP;

    default:
        return -1;
    }
}


static gboolean qti_start_data_call(gpointer user_data)
{
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)user_data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;

    DBG("[%s] cid %u. data_handler: %p", gcd->modemPath, gcd->active_context, gcd->data_handle);

    status = mmclient_data_start_call(gcd->data_handle, &(gcd->call_params));

    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] cid %u start data call return OK. data_handler: %p",
                gcd->modemPath, gcd->active_context, gcd->data_handle);
        return TRUE;
    }
    else {
        DBG("[%s] cid %u start data call return failure. data_handler: %p",
                gcd->modemPath, gcd->active_context, gcd->data_handle);
        return FALSE;
    }
}


gboolean qti_start_data_call_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)retry_data->data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    ofono_gprs_context_cb_t cb = retry_data->user_cb;
    struct pri_context *pri_ctx = (struct pri_context *)retry_data->user_data;

    if (result == QTI_SUCCESS) {
        DBG("[%s] cid %u start data call return OK ", gcd->modemPath, gcd->active_context);
        gcd->state = STATE_ENABLING;
    }
    else {
        ofono_error("[%s] cid %u start data call return failure ", gcd->modemPath, gcd->active_context);

        ofono_gprs_set_permanent(pri_ctx, 0, 0);
        set_context_disconnected(gcd);
        CALLBACK_WITH_FAILURE(cb, retry_data->user_data);
    }

    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
}

#define MAX_START_DATA_CALL_RETRIES 3
#define START_DATA_CALL_RETRY_TIME_S 10


static gboolean qti_activate_primary_delay(gpointer data)
{
    struct gprs_activate_primary_data* gap_data = (struct gprs_activate_primary_data*)data;
    struct pri_context * pri_ctx = NULL;

    struct ofono_gprs_context *gc = gap_data->gc;
    const struct ofono_gprs_primary_context *ctx = gap_data->ctx;
    ofono_gprs_context_cb_t cb = gap_data->cb;
    void *user_data = gap_data->user_data;
    pri_ctx = (struct pri_context *)user_data;
    struct qti_retry_data* start_call_retry_data;

    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);

    const char *interface;
    mmclient_status_t status;
    DBG("[%s] cid %u", gcd->modemPath, ctx->cid);

    gcd->active_context = ctx->cid;
    gcd->gprs_cb = cb;
    gcd->cb_data = user_data;
    gcd->call_end_reason_permanent = 0;
    gcd->call_end_reason_throttled_time_in_sec = 0;

    gcd->call_params.ip_family = to_mmclient_proto(ctx->proto);
    if (gcd->call_params.ip_family == -1)
         goto error;

    gcd->call_params.auth_pref = to_mmclient_auth_method(ctx->auth_method);
    if (gcd->call_params.auth_pref == -1)
         goto error;

    gcd->call_params.tech_pref = MMCLIENT_TECH_PREF_NONE; // dynamic
    strncpy(gcd->call_params.apn_name, ctx->apn, strlen(ctx->apn));
    strncpy(gcd->call_params.user_name, ctx->username, strlen(ctx->username));
    strncpy(gcd->call_params.password, ctx->password, strlen(ctx->password));

    DBG("[%s] cid %u apn: %s, username: %s, password: %s", gcd->modemPath,
            gcd->active_context, ctx->apn, ctx->username, ctx->password);

    start_call_retry_data = g_try_new0(struct qti_retry_data, 1);

    start_call_retry_data->retries = &(gcd->start_call_retries);
    start_call_retry_data->maxRetries = MAX_START_DATA_CALL_RETRIES;
    start_call_retry_data->timeout = START_DATA_CALL_RETRY_TIME_S;
    start_call_retry_data->func = qti_start_data_call;
    start_call_retry_data->cb = qti_start_data_call_cb;
    start_call_retry_data->data = gc;

    start_call_retry_data->user_cb = cb;
    start_call_retry_data->user_data = user_data;
    snprintf(start_call_retry_data->name, sizeof(start_call_retry_data->name),
            "[%s] cid %u trying to start data call", gcd->modemPath, gcd->active_context);

    gcd->retry_data_list = qti_retry_data_list_append(gcd->modemPath,
                        gcd->retry_data_list, start_call_retry_data);
    qti_retry_method_invoke(start_call_retry_data);
    g_free(gap_data);

    return FALSE;

error:

    ofono_gprs_set_permanent(pri_ctx, 0, 0);
    set_context_disconnected(gcd);
    CALLBACK_WITH_FAILURE(cb, user_data);
    g_free(gap_data);

    return FALSE;
}


static void qti_activate_primary(struct ofono_gprs_context *gc,
                                const struct ofono_gprs_primary_context *ctx,
                                ofono_gprs_context_cb_t cb, void *user_data)
{
    struct gprs_activate_primary_data* data;
    struct pri_context * pri_ctx = (struct pri_context *)user_data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);

    ofono_info("[%s] %s cid %u", gcd->modemPath, __func__, ctx->cid);

    data = g_try_new0(struct gprs_activate_primary_data, 1);
    data->gc = gc;
    data->ctx = ctx;
    data->cb = cb;
    data->user_data = user_data;

    gcd->active_context = ctx->cid;

    // reset
    ofono_gprs_set_permanent(pri_ctx, 0, 0);

    qti_get_data_handler_delay(data);
}


static void qti_mmclient_release_data_handler(struct gprs_context_data *data)
{
    mmclient_status_t status;
    DBG("");

    // release the data handler
    if (data->data_handle != NULL) {
        status = mmclient_data_release_srvc_hndl(data->data_handle);
        data->data_handle = NULL;
        DBG("[%s] cid %u mmclient_data_release_srvc_hndl: status: %d", data->modemPath,
                data->active_context, status);

        if (status != MMCLIENT_SUCCESS) {
            ofono_error("[%s] cid %u Can not release data service handle(%p)",
                    data->modemPath, data->active_context, data->data_handle);
        }
    }
}


static gboolean qti_disconnet_data_call(gpointer user_data)
{
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)user_data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;

    DBG("[%s] cid %u", gcd->modemPath, gcd->active_context);

    status = mmclient_data_stop_call(gcd->data_handle);

    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] cid %u calling stop call OK ", gcd->modemPath, gcd->active_context);
        return TRUE;
    }
    else {
        DBG("[%s] cid %u calling stop call failure", gcd->modemPath, gcd->active_context);
        return FALSE;
    }
}

gboolean qti_disconnet_data_call_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)retry_data->data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    ofono_gprs_context_cb_t cb = retry_data->user_cb;
    struct pri_context *pri_ctx = (struct pri_context *)retry_data->user_data;
    gint active_ctx_cid;

    if (result == QTI_SUCCESS) {
        DBG("[%s] cid %u disconnect data call return OK ", gcd->modemPath, gcd->active_context);
        gcd->state = STATE_DISABLING;
    }
    else {
        ofono_error("[%s] cid %u disconnect data call return failure ", gcd->modemPath, gcd->active_context);
        ofono_gprs_set_permanent(pri_ctx, 0, 0);
        CALLBACK_WITH_FAILURE(cb, retry_data->user_data);
    }

    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
}


#define MAX_STOP_DATA_CALL_RETRIES 3
#define STOP_DATA_CALL_RETRY_TIME_S 10


static gboolean qti_deactivate_primary_delay(gpointer data)
{
    struct gprs_deactivate_primary_data* gdp_data = (struct gprs_deactivate_primary_data*)data;

    struct ofono_gprs_context *gc = gdp_data->gc;
    unsigned int cid = gdp_data->cid;
    ofono_gprs_context_cb_t cb = gdp_data->cb;
    void *user_data = gdp_data->user_data;
    struct qti_retry_data* stop_call_retry_data;

    struct gprs_context_data *gcd_data = ofono_gprs_context_get_data(gc);

    ofono_info("[%s] %s cid %u", gcd_data->modemPath, __func__, cid);

    gcd_data->gprs_cb = cb;
    gcd_data->cb_data = user_data;

    stop_call_retry_data = g_try_new0(struct qti_retry_data, 1);

    stop_call_retry_data->retries = &(gcd_data->stop_call_retries);
    stop_call_retry_data->maxRetries = MAX_STOP_DATA_CALL_RETRIES;
    stop_call_retry_data->timeout = STOP_DATA_CALL_RETRY_TIME_S;
    stop_call_retry_data->func = qti_disconnet_data_call;
    stop_call_retry_data->cb = qti_disconnet_data_call_cb;
    stop_call_retry_data->data = gc;

    stop_call_retry_data->user_cb = cb;
    stop_call_retry_data->user_data = user_data;
    snprintf(stop_call_retry_data->name, sizeof(stop_call_retry_data->name),
            "[%s] cid %u trying to disconnect data call",
            gcd_data->modemPath, gcd_data->active_context);

    gcd_data->retry_data_list = qti_retry_data_list_append(gcd_data->modemPath,
                        gcd_data->retry_data_list, stop_call_retry_data);
    qti_retry_method_invoke(stop_call_retry_data);

    g_free(gdp_data);

    return FALSE;
}

static void qti_deactivate_primary(struct ofono_gprs_context *gc,
                                unsigned int cid,
                                ofono_gprs_context_cb_t cb, void *user_data)
{
    struct gprs_deactivate_primary_data* data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);

    ofono_info("[%s] %s cid %u", __func__, gcd->modemPath, cid);

    data = g_try_new0(struct gprs_deactivate_primary_data, 1);

    data->gc = gc;
    data->cid = cid;
    data->cb = cb;
    data->user_data = user_data;
    qti_deactivate_primary_delay(data);
}


static gboolean qti_get_data_call_info(gpointer user_data)
{
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)user_data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;

    DBG("[%s] cid %u", gcd->modemPath, gcd->active_context);

    status = mmclient_data_get_call_info(gcd->data_handle, &gcd->call_info);

    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] cid %u get data call info return OK ", gcd->modemPath, gcd->active_context);
        return TRUE;
    }
    else {
        DBG("[%s] cid %u get data call info failure", gcd->modemPath, gcd->active_context);
        return FALSE;
    }
}


gboolean qti_get_data_call_info_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)retry_data->data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    ofono_gprs_context_cb_t cb = retry_data->user_cb;
    uint32_t num_addrs;
    char iface[MMCLIENT_MAX_IFACE_NAME_LEN + 1];
    int retVal;

    if (result == QTI_SUCCESS) {

        num_addrs = gcd->call_info.num_addrs;
        DBG("[%s] cid %u num_addrs=%d", gcd->modemPath, gcd->active_context, num_addrs);

        if (num_addrs < 1) {
            ofono_error("[%s] cid %u The IP address number is 0", gcd->modemPath, gcd->active_context);
            goto error;
        }

        strncpy (iface, gcd->call_info.iface, sizeof(iface));
        DBG("[%s] cid %u interface=%s", gcd->modemPath, gcd->active_context, iface);
        if (strlen(iface) == 0) {
            ofono_error("[%s] cid %u  Call information is NULL", gcd->modemPath, gcd->active_context);
            goto error;
        }

        ofono_gprs_context_set_interface(gc, iface);

        if (gcd->call_info.addrs[0].iface_addr.ip_type == AF_INET)
            retVal = gprs_context_set_ipv4_settings(gc, &(gcd->call_info.addrs[0]));
        else
            retVal = gprs_context_set_ipv6_settings(gc, &(gcd->call_info.addrs[0]));

        if (retVal != 0) {
            ofono_error("[%s] cid %u can not set up IP information", gcd->modemPath, gcd->active_context);
            goto error;
        }
        else {
            DBG("[%s] cid %u get data call info return OK ", gcd->modemPath, gcd->active_context);
            goto success;
        }

    }
    else {
        ofono_error("[%s] cid %u  %s: Can not get call info from modem manager!",
                gcd->modemPath, gcd->active_context, __func__);
        goto error;
    }

success:
    if (gcd->state == STATE_ENABLING) {
        CALLBACK_WITH_SUCCESS(cb, retry_data->user_data);
    }
    gcd->state = STATE_ACTIVE;

    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
    return TRUE;

error:
    CALLBACK_WITH_FAILURE(cb, retry_data->user_data);

    if (gcd->state == STATE_ENABLING) {
        gcd->state = STATE_IDLE;
    }
    else if (gcd->state == STATE_ACTIVE) {
        // stay in active
    }

    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
    return FALSE;
}


static gboolean qti_get_data_call_disconnect_reason(gpointer user_data)
{
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)user_data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;

    DBG("[%s] cid %u", gcd->modemPath, gcd->active_context);

    status = mmclient_data_get_call_end_reason(gcd->data_handle, &(gcd->ce));

    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] cid %u get data call disconnect reason return OK ", gcd->modemPath, gcd->active_context);
        return TRUE;
    }
    else {
        DBG("[%s] cid %u get data call disconnect reason failure", gcd->modemPath, gcd->active_context);
        return FALSE;
    }
}

static int qti_get_reason_permanent(struct gprs_context_data *gcd)
{
    int permanent = 0;

    if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V4) {
        DBG("[%s] cid %u is_ipv4_reason_permanent %d is_ipv4_throttled %d", gcd->modemPath,
                                gcd->active_context, gcd->ce.is_ipv4_reason_permanent,
                                gcd->ce.throttle_info.is_ipv4_throttled);

        permanent = gcd->ce.is_ipv4_reason_permanent;
        if (permanent == 0
                && (! gcd->ce.throttle_info.is_ipv4_throttled)) {
                permanent = 1;
        }
    }
    else if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V6) {
        DBG("[%s] cid %u is_ipv6_reason_permanent %d is_ipv6_throttled %d", gcd->modemPath,
                                gcd->active_context, gcd->ce.is_ipv6_reason_permanent,
                                gcd->ce.throttle_info.is_ipv6_throttled);

        permanent = gcd->ce.is_ipv6_reason_permanent;
        if (permanent == 0
                && (! gcd->ce.throttle_info.is_ipv6_throttled)) {
                permanent = 1;
        }
    }

    return permanent;
}

static int qti_get_throttle_time(struct gprs_context_data *gcd)
{
    int throttle_time = 0;

    if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V4) {
        throttle_time = gcd->ce.throttle_info.remaining_ipv4_throttled_time;
    }
    else if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V6) {
        throttle_time = gcd->ce.throttle_info.remaining_ipv6_throttled_time;
    }

    DBG("[%s] cid %u throttle_time %d", gcd->modemPath,
                            gcd->active_context, throttle_time);
    if (throttle_time > 0) {
        throttle_time = throttle_time / 1000 + 1;
    }

    return throttle_time;
}


gboolean qti_get_data_call_disconnect_reason_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_gprs_context *gc = (struct ofono_gprs_context *)retry_data->data;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);

    if (result == QTI_SUCCESS) {

        if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V4) {
            mmclient_ce_info_t ip4 = gcd->ce.ip4;

            gcd->call_end_reason_permanent = qti_get_reason_permanent(gcd);
            gcd->call_end_reason_throttled_time_in_sec = qti_get_throttle_time(gcd);

            ofono_error("[%s] cid %u %s Ip4 call disconnected. type: %d code: %d permanent: %d, throttled_time(Milliseconds): %d",
                    gcd->modemPath, gcd->active_context, __func__, ip4.type, ip4.code,
                    gcd->call_end_reason_permanent,
                    gcd->call_end_reason_throttled_time_in_sec);
        }
        else if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V6)    {
            mmclient_ce_info_t ip6 = gcd->ce.ip6;

            gcd->call_end_reason_permanent = qti_get_reason_permanent(gcd);
            gcd->call_end_reason_throttled_time_in_sec = qti_get_throttle_time(gcd);

            ofono_error("[%s] cid %u %s Ip6 call disconnected. type: %d code: %d permanent: %d, throttled_time(Milliseconds): %d",
                    gcd->modemPath, gcd->active_context, __func__, ip6.type, ip6.code,
                    gcd->call_end_reason_permanent,
                    gcd->call_end_reason_throttled_time_in_sec);
        }
        else if (gcd->ce.ip_family == MMCLIENT_IP_FAMILY_V4V6) {
            mmclient_ce_info_t ip6 = gcd->ce.ip6;
            mmclient_ce_info_t ip4 = gcd->ce.ip4;
            ofono_error("[%s] cid %u %s Ip4 call disconnected. type: %d code: %d permanent: %d, throttled_time(Milliseconds): %d",
                    gcd->modemPath, gcd->active_context, __func__, ip4.type, ip4.code,
                    gcd->ce.is_ipv4_reason_permanent,
                    gcd->ce.throttle_info.remaining_ipv4_throttled_time);
            ofono_error("[%s] cid %u %s Ip6 call disconnected. type: %d code: %d permanent: %d, throttled_time(Milliseconds): %d",
                    gcd->modemPath, gcd->active_context, __func__, ip6.type, ip6.code,
                    gcd->ce.is_ipv6_reason_permanent,
                    gcd->ce.throttle_info.remaining_ipv6_throttled_time);
        }
    }
    else {
        ofono_error("[%s] cid %u get data call disconnect reason return failure ", gcd->modemPath, gcd->active_context);
    }

    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
}


#define MAX_CALL_INFO_RETRIES 3
#define CALL_INFO_RETRY_TIME_S 5

#define MAX_DISCONNECT_REASON_RETRIES 3
#define DISCONNECT_REASON_RETRY_TIME_S 5

void qti_mmclient_data_cb_func_t(mmclient_data_hndl_t *data_hndl , void *user_data,
                                    mmclient_data_call_evt_t evt)
{
    mmclient_status_t status;
    mmclient_call_info_t call_info;
    int retVal;

    struct ofono_gprs_context *gc;
    struct gprs_context_data *data;
    struct qti_retry_data *retry_data;
    struct pri_context * pri_ctx = NULL;

    uint32_t num_addrs;
    char iface[MMCLIENT_MAX_IFACE_NAME_LEN + 1];

    if (data_hndl == NULL)
    {
        ofono_error("[%s] invalid mmclient_data_cb. data_hndl is NULL ",  __func__);
        return;
    }

    if (user_data == NULL)
    {
        ofono_error("[%s] invalid mmclient_data_cb. user_data is NULL ",  __func__);
        return;
    }

    data = (struct gprs_context_data *)user_data;

    g_rec_mutex_lock(&lock);
    DBG("gprs-context locked");

    gc = g_hash_table_lookup(hash_gcd, data);
    if (gc == NULL) {
        DBG("Can not find the gcd: %p", data);
        goto finish;
    }

    pri_ctx = (struct pri_context *)data->cb_data;

    DBG("[%s] cid %u %s data_handler: %p", data->modemPath, data->active_context, __func__, data->data_handle);

    retry_data = g_try_new0(struct qti_retry_data, 1);

    switch (evt)
    {
    case MMCLIENT_DATA_EVT_NET_NO_NET:  // Call disconnected
        ofono_info("[%s] cid %u Data Call Disconnected. data_handl %p ", data->modemPath,
                        data->active_context, data_hndl);

        retry_data->retries = &(data->get_call_disconnect_reason_retries);
        retry_data->maxRetries = MAX_DISCONNECT_REASON_RETRIES;
        retry_data->timeout = DISCONNECT_REASON_RETRY_TIME_S;
        retry_data->cb = qti_get_data_call_disconnect_reason_cb;
        retry_data->func = qti_get_data_call_disconnect_reason;
        retry_data->data = gc;
        snprintf(retry_data->name, sizeof(retry_data->name),
                "[%s] cid %u trying to get disconnect reason", data->modemPath, data->active_context);

        data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                            data->retry_data_list, retry_data);
        qti_retry_method_invoke(retry_data);

        if (data->state == STATE_DISABLING) {
            ofono_gprs_set_permanent(pri_ctx, 0, 0); // only let modem decide permanent or not
            set_context_disconnected(data);
            CALLBACK_WITH_SUCCESS(data->gprs_cb, data->cb_data);
        }
        else if (data->state == STATE_ENABLING) {

            ofono_gprs_set_permanent(pri_ctx,
                    data->call_end_reason_permanent, data->call_end_reason_throttled_time_in_sec);
            set_context_disconnected(data);
            CALLBACK_WITH_FAILURE(data->gprs_cb, data->cb_data);
        }
        else if (data->state == STATE_ACTIVE) {

            ofono_info("[%s] cid %u %s unsolicited call disconnect", data->modemPath, data->active_context, __func__);
            ofono_gprs_context_deactivated_v2(gc, data->active_context, 0, 0);
            set_context_disconnected(data);
        }

        break;

    case MMCLIENT_DATA_EVT_NET_DELADDR:       //Address was removed from the interface
        ofono_info("[%s] cid %u Address deleted", data->modemPath, data->active_context);
        break;

    case MMCLIENT_DATA_EVT_NET_NEWADDR:       // A new address was added on an existing call
        ofono_info("[%s] cid %u New address added", data->modemPath, data->active_context);
        goto get_call_info;

    case MMCLIENT_DATA_EVT_NET_RECONFIGURED:  // Existing call address was reconfigured
        ofono_info("[%s] cid %u address reconfigured", data->modemPath, data->active_context);
        goto get_call_info;

    case MMCLIENT_DATA_EVT_NET_IS_CONN:       // call connected
        ofono_info("[%s] cid %u Call connected", data->modemPath, data->active_context);
        goto get_call_info;
    }
    goto finish;

get_call_info:

    retry_data->retries = &(data->get_call_info_retries);
    retry_data->maxRetries = MAX_CALL_INFO_RETRIES;
    retry_data->timeout = CALL_INFO_RETRY_TIME_S;
    retry_data->cb = qti_get_data_call_info_cb;
    retry_data->func = qti_get_data_call_info;
    retry_data->data = gc;

    retry_data->user_cb = data->gprs_cb;
    retry_data->user_data = data->cb_data;
    snprintf(retry_data->name, sizeof(retry_data->name),
            "[%s] cid %u trying to get data call info", data->modemPath, data->active_context);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, retry_data);
    qti_retry_method_invoke(retry_data);

finish:
    g_rec_mutex_unlock(&lock);
    DBG("gprs-context unlocked");
}


static gboolean qti_get_data_handler(gpointer user_data)
{
    struct gprs_activate_primary_data* activate_data
               = (struct gprs_activate_primary_data*)user_data;
    struct ofono_gprs_context *gc = activate_data->gc;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;

    gcd->data_handle = mmclient_data_get_srvc_hndl(gcd->nad_handle, qti_mmclient_data_cb_func_t, gcd, &status);

    if (gcd->data_handle != NULL && status == MMCLIENT_SUCCESS) {
        DBG("[%s] cid %u get data handle OK. data_handler: %s ",
                gcd->modemPath, gcd->active_context, gcd->data_handle);
        return TRUE;
    }
    else {
        DBG("[%s] cid %u %s: get data handle failed", gcd->modemPath, gcd->active_context, __func__);
        return FALSE;
    }
}

gboolean qti_get_data_handler_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct gprs_activate_primary_data* activate_data
               = (struct gprs_activate_primary_data*)retry_data->data;
    ofono_gprs_context_cb_t cb = retry_data->user_cb;

    struct ofono_gprs_context *gc = activate_data->gc;
    struct gprs_context_data *gcd = ofono_gprs_context_get_data(gc);

    if (result == QTI_SUCCESS) {
         ofono_info("[%s] cid %u %s data_handle: %p", gcd->modemPath, gcd->active_context,
                      __func__, gcd->data_handle);
         qti_activate_primary_delay(activate_data);
    }
    else {
        ofono_error("[%s] cid %u %s: failed to get data handle", gcd->modemPath,
                    gcd->active_context, __func__);
        gcd->active_context = -1;
        CALLBACK_WITH_FAILURE(cb, retry_data->user_data);
    }
    retry_data->retry_src_id = 0;
    gcd->retry_data_list = qti_retry_data_list_remove(gcd->modemPath, gcd->retry_data_list, retry_data);
}

#define MAX_DATA_HANDLE_RETRIES 20
#define DATA_HANDLE_RETRY_TIME_S 5

static gboolean qti_get_data_handler_delay(gpointer activate_data)
{
    struct gprs_activate_primary_data* the_activate_data
                = (struct gprs_activate_primary_data*)activate_data;
    struct ofono_gprs_context *gc = the_activate_data->gc;
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    struct qti_retry_data *data_handle_retry_data = NULL;

    DBG("[%s] cid %u %s", data->modemPath, data->active_context, __func__);

    data_handle_retry_data = g_try_new0(struct qti_retry_data, 1);

    data_handle_retry_data->retries = &(data->data_handle_retries);
    data_handle_retry_data->maxRetries = MAX_DATA_HANDLE_RETRIES;
    data_handle_retry_data->timeout = DATA_HANDLE_RETRY_TIME_S;
    data_handle_retry_data->cb = qti_get_data_handler_cb;
    data_handle_retry_data->func = qti_get_data_handler;
    data_handle_retry_data->data = activate_data;

    data_handle_retry_data->user_cb = the_activate_data->cb;
    data_handle_retry_data->user_data = the_activate_data->user_data;

    snprintf(data_handle_retry_data->name, sizeof(data_handle_retry_data->name),
            "[%s] cid %u trying to get data handler", data->modemPath, data->active_context);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, data_handle_retry_data);
    qti_retry_method_invoke(data_handle_retry_data);

    return FALSE;
}


static int qti_gprs_context_probe(struct ofono_gprs_context *gc,
                                        unsigned int vendor, void *data)
{
    struct gprs_context_data *gcd = g_new0(struct gprs_context_data, 1);
    struct qti_data *qti_data = data;

    if (gcd == NULL) {
        DBG(" gcd NULL Pointer : %s",  __func__);
        return -1;
    }

    snprintf(gcd->modemPath, sizeof(gcd->modemPath), "%s(vendor:%d)", ofono_modem_get_path(qti_data->modem), vendor);
    gcd->nad_handle = qti_data->nad_handle;

    g_rec_mutex_lock(&lock);
    DBG("gprs-context locked");
    g_hash_table_insert(hash_gcd, gcd, gc);
    DBG("Added gcd %p", gcd);
    g_rec_mutex_unlock(&lock);
    DBG("gprs-context unlocked");

    DBG("[%s] %s", gcd->modemPath, __func__);
    ofono_gprs_context_set_data(gc, gcd);

    if (gcd->nad_handle == NULL) {
        DBG("[%s] %s gcd->nad_handle is NULL", gcd->modemPath, __func__);
        return -1;
    }

    DBG("[%s] %s gcd->nad_handle: %s", gcd->modemPath, __func__, gcd->nad_handle);
    return 0;

}


static void qti_gprs_context_remove(struct ofono_gprs_context *gc)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);

    g_rec_mutex_lock(&lock);
    DBG("gprs-context locked");
    g_hash_table_remove(hash_gcd, data);
    DBG("removed gcd: %p", data);

    set_context_disconnected(data);
    ofono_gprs_context_set_data(gc, NULL);

    while (data->retry_data_list != NULL) {
        struct qti_retry_data* retry_data = (struct qti_retry_data*)data->retry_data_list->data;
        data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list,  retry_data);
    }

    g_free(data);
    g_rec_mutex_unlock(&lock);
    DBG("gprs-context unlocked");
}

static struct ofono_gprs_context_driver driver =
{
    .name               = QTIMODEM,
    .probe              = qti_gprs_context_probe,
    .remove             = qti_gprs_context_remove,
    .activate_primary   = qti_activate_primary,
    .deactivate_primary = qti_deactivate_primary,
};

void qti_gprs_context_init(void)
{
    ofono_gprs_context_driver_register(&driver);
    hash_gcd = g_hash_table_new(g_direct_hash, g_direct_equal);
}

void qti_gprs_context_exit(void)
{
    g_hash_table_destroy(hash_gcd);
    ofono_gprs_context_driver_unregister(&driver);
}
