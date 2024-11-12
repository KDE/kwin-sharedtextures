/*
 * Daimler AG ("COMPANY") CONFIDENTIAL
 * Unpublished Copyright (c) 2023 Daimler AG, All Rights Reserved.
 *
 * NOTICE:  All information contained herein is, and remains the property of COMPANY. The intellectual and
 * technical concepts contained herein are proprietary to COMPANY and may be covered by U.S. and Foreign
 * Patents, patents in process, and are protected by trade secret or copyright law. Dissemination of this
 * information or reproduction of this material is strictly forbidden unless prior written permission is obtained
 * from COMPANY.  Access to the source code contained herein is hereby forbidden to anyone except current
 * COMPANY employees, managers or contractors who have executed Confidentiality and Non-disclosure agreements
 * explicitly covering such access.
 *
 * The copyright notice above does not evidence any actual or intended publication or
 * disclosure  of  this source code, which includes information that is confidential and/or proprietary,
 * and is a trade secret, of  COMPANY. ANY REPRODUCTION, MODIFICATION, DISTRIBUTION, PUBLIC  PERFORMANCE,
 * OR PUBLIC DISPLAY OF OR THROUGH USE  OF THIS  SOURCE CODE  WITHOUT  THE EXPRESS WRITTEN CONSENT OF
 * COMPANY IS STRICTLY PROHIBITED, AND IN VIOLATION OF APPLICABLE LAWS AND INTERNATIONAL TREATIES.  THE
 * RECEIPT OR POSSESSION OF  THIS SOURCE CODE AND/OR RELATED INFORMATION DOES NOT CONVEY OR IMPLY ANY RIGHTS
 * TO REPRODUCE, DISCLOSE OR DISTRIBUTE ITS CONTENTS, OR TO MANUFACTURE, USE, OR SELL ANYTHING THAT IT  MAY
 * DESCRIBE, IN WHOLE OR IN PART.
 */

#include <QDebug>
#include <QMap>
#include <QString>
#include <QTimer>
#if defined(Q_OS_LINUX)
#include <fcntl.h>
#endif
#include <wayland_server.h>
#include <wayland/display.h>
#include "qwayland-server-mbition-shared-textures-unstable-v2.h"
#include "shared_textures_interface_v2.h"
#include "kwinsharedtextures_logging.h"

class PublishedTexturePrivate;
class RequestedTexturePrivate;

using namespace KWin;

class SharedTextureManagerV2Private : public QtWaylandServer::zmbition_shared_textures_manager_v2
{
public:
    SharedTextureManagerV2Private(SharedTextureManagerV2 *q);

    void destroyPublishedTexture(PublishedTexturePrivate *pubtex);
    void destroyRequestedTexture(RequestedTexturePrivate *reqtex);

    SharedTextureManagerV2 *q;
    QMap<QString, PublishedTexturePrivate *> idMap;
    QMap<QString, QList<RequestedTexturePrivate *>> m_waitlist;
    QMap<RequestedTexturePrivate, RequestedTexturePrivate *> requests;

protected:
    void zmbition_shared_textures_manager_v2_publish(Resource *resource, uint32_t texture, const QString &id,
                                                     int32_t fd, uint32_t width, uint32_t height, uint32_t format,
                                                     uint32_t offset, uint32_t stride, uint32_t modifier_hi, uint32_t modifier_lo) override;
    void zmbition_shared_textures_manager_v2_request(Resource *resource, uint32_t texture, const QString &id) override;
    void zmbition_shared_textures_manager_v2_destroy(Resource *resource) override;
};

class PublishedTexturePrivate : public QtWaylandServer::zmbition_published_texture_v2
{
public:
    PublishedTexturePrivate(SharedTextureManagerV2Private *man, wl_resource *resource);

    QString id;
    int32_t fd;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t offset;
    uint32_t stride;
    uint32_t modifier_hi;
    uint32_t modifier_lo;
    QList<RequestedTexturePrivate *> requesters;

    SharedTextureManagerV2Private *manager;

protected:
    void zmbition_published_texture_v2_destroy_resource(Resource *resource) override;
    void zmbition_published_texture_v2_destroy(Resource *resource) override;
};

class RequestedTexturePrivate : public QtWaylandServer::zmbition_requested_texture_v2
{
public:
    RequestedTexturePrivate(SharedTextureManagerV2Private *man, wl_resource *resource);

    SharedTextureManagerV2Private *manager;

protected:
    void zmbition_requested_texture_v2_destroy_resource(Resource *resource) override;
    void zmbition_requested_texture_v2_destroy(Resource *resource) override;
};

// texture manager ----------------------------------------------------------------------------------------------------
SharedTextureManagerV2Private::SharedTextureManagerV2Private(SharedTextureManagerV2 *q)
    : QtWaylandServer::zmbition_shared_textures_manager_v2(*waylandServer()->display(), 1)
    , q(q)
{
}

void SharedTextureManagerV2Private::destroyPublishedTexture(PublishedTexturePrivate *pubtex)
{
    for (const auto req : qAsConst(pubtex->requesters)) {
        if (req->resource())
            req->send_unpublished();
    }
    idMap.remove(pubtex->id);
    delete pubtex;
}

void SharedTextureManagerV2Private::destroyRequestedTexture(RequestedTexturePrivate *reqtex)
{
    QMap<QString, PublishedTexturePrivate *>::const_iterator i = idMap.constBegin();
    while (i != idMap.constEnd()) {
        i.value()->requesters.removeOne(reqtex);
        ++i;
    }
    for (auto it = m_waitlist.begin(); it != m_waitlist.end(); ) {
        it->removeAll(reqtex);
        if (it->isEmpty()) {
            it = m_waitlist.erase(it);
        } else {
            ++it;
        }
    }
    delete reqtex;
}

void SharedTextureManagerV2Private::zmbition_shared_textures_manager_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES) << "Shared texture manager destroy";
    Q_UNUSED(resource)
    for (auto reqs : std::as_const(m_waitlist)) {
        for (auto req : std::as_const(reqs)) {
            req->send_error();
        }
    }
    m_waitlist.clear();

    QMap<QString, PublishedTexturePrivate *>::const_iterator i = idMap.constBegin();
    while (i != idMap.constEnd()) {
        for (const auto req : qAsConst(i.value()->requesters))
            delete req;
        delete i.value();
        ++i;
    }
}

static void connectRequestToPublisher(RequestedTexturePrivate* req, PublishedTexturePrivate *pub)
{
    pub->requesters.append(req);
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "  -> send requested texture ready [" << pub->resource()->handle << ":" << req->resource()->handle << "]";
    req->send_ready(pub->fd, pub->width, pub->height, pub->format, pub->offset, pub->stride, pub->modifier_hi, pub->modifier_lo);
}

void SharedTextureManagerV2Private::zmbition_shared_textures_manager_v2_publish(
    Resource *resource, uint32_t texture, const QString &id, int32_t fd, uint32_t width, uint32_t height, uint32_t format,
    uint32_t offset, uint32_t stride, uint32_t modifier_hi, uint32_t modifier_lo)
{
    uint64_t modifier = ((uint64_t) modifier_hi << 32) | (uint64_t) modifier_lo;

    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Publish id: " << id << ", fd: " << fd << ", format: " << format << ", width: " << width
                       << ", height: " << height << ", offset: " << offset << ", stride: " << stride << ", modifier: " << modifier;

    wl_resource *handle = wl_resource_create(resource->client(), &zmbition_published_texture_v2_interface,
                                             resource->version(), texture);
    if (!handle) {
        wl_client_post_no_memory(resource->client());
        return;
    }

    PublishedTexturePrivate *pub = new PublishedTexturePrivate(this, handle);
    pub->id = id;
    pub->fd = fd;
    pub->width = width;
    pub->height = height;
    pub->format = format;
    pub->offset = offset;
    pub->stride = stride;
    pub->modifier_hi = modifier_hi;
    pub->modifier_lo = modifier_lo;

    if (idMap.contains(id)) {
        qCWarning(KWIN_SHAREDTEXTURES) << "Replace already published texture:" << id;
        destroyPublishedTexture(idMap.value(id));
    }

#if defined(Q_OS_LINUX)
    if (fcntl(fd, F_GETFD) == -1) {
        qCWarning(KWIN_SHAREDTEXTURES).nospace() << "  -> send published texture error [" << handle << ":] - bad file descriptor";
        pub->send_error();
        return;
    }
#endif

    idMap.insert(id, pub);
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "  -> send published texture success [" << handle << ":]";
    pub->send_published();

    const auto reqs = m_waitlist.take(id);
    for (auto req : reqs) {
        connectRequestToPublisher(req, pub);
    }
}

void SharedTextureManagerV2Private::zmbition_shared_textures_manager_v2_request(Resource *resource, uint32_t texture,
                                                                              const QString &id)
{
    qCDebug(KWIN_SHAREDTEXTURES) << "Request id:" << id;

    wl_resource *handle = wl_resource_create(resource->client(), &zmbition_requested_texture_v2_interface, 1, texture);
    if (!handle) {
        wl_client_post_no_memory(resource->client());
        return;
    }
    auto req = new RequestedTexturePrivate(this, handle);

    PublishedTexturePrivate *pub = idMap.value(id);
    if (pub) {
        connectRequestToPublisher(req, pub);
    } else {
        qCWarning(KWIN_SHAREDTEXTURES).nospace() << "  -> send requested texture " << id << " for unpublished texture, waiting";
        m_waitlist[id] += req;
        req->send_pending();
    }
}

SharedTextureManagerV2::SharedTextureManagerV2()
    : KWin::Plugin()
    , d(new SharedTextureManagerV2Private(this))
{
    //qCritical() << "SharedTextureManagerV2 constructor";
}

SharedTextureManagerV2::~SharedTextureManagerV2()
{
}

// published texture --------------------------------------------------------------------------------------------------
PublishedTexturePrivate::PublishedTexturePrivate(SharedTextureManagerV2Private *man, wl_resource *resource)
    : QtWaylandServer::zmbition_published_texture_v2(resource)
    , manager(man)
{
}

void PublishedTexturePrivate::zmbition_published_texture_v2_destroy_resource(Resource *resource)
{
    // called when client terminates
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture resource: " << id << " [" << resource->handle << ":]";
    manager->destroyPublishedTexture(this);
}

void PublishedTexturePrivate::zmbition_published_texture_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture: " << id << " [" << resource->handle << ":]";
    manager->destroyPublishedTexture(this);
}

// requested texture --------------------------------------------------------------------------------------------------
RequestedTexturePrivate::RequestedTexturePrivate(SharedTextureManagerV2Private *man, wl_resource *resource)
    : QtWaylandServer::zmbition_requested_texture_v2(resource)
    , manager(man)
{
}

void RequestedTexturePrivate::zmbition_requested_texture_v2_destroy_resource(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture resource [:" << resource->handle << "]";
    manager->destroyRequestedTexture(this);
}

void RequestedTexturePrivate::zmbition_requested_texture_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture [:" << resource->handle << "]";
    manager->destroyRequestedTexture(this);
}
