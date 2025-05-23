/*
    SPDX-FileCopyrightText: 2024 Aleix Pol Gonzalez <aleix.pol_gonzalez@mbition.io>

    SPDX-License-Identifier: GPL-2.0-or-later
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

class PublishedTextureV2Private;
class RequestedTextureV2Private;

using namespace KWin;

class SharedTextureManagerV2Private : public QtWaylandServer::zmbition_shared_textures_manager_v2
{
public:
    SharedTextureManagerV2Private(SharedTextureManagerV2 *q);
    ~SharedTextureManagerV2Private();

    void destroyPublishedTexture(PublishedTextureV2Private *pubtex);
    void destroyRequestedTexture(RequestedTextureV2Private *reqtex);

    SharedTextureManagerV2 *q;
    QMap<QString, PublishedTextureV2Private *> idMap;
    QMap<QString, QList<RequestedTextureV2Private *>> m_waitlist;

protected:
    void zmbition_shared_textures_manager_v2_publish(Resource *resource, uint32_t texture, const QString &id,
                                                     int32_t fd, uint32_t width, uint32_t height, uint32_t format,
                                                     uint32_t offset, uint32_t stride, uint32_t modifier_hi, uint32_t modifier_lo) override;
    void zmbition_shared_textures_manager_v2_request(Resource *resource, uint32_t texture, const QString &id) override;
    void zmbition_shared_textures_manager_v2_destroy(Resource *resource) override;
};

class PublishedTextureV2Private : public QtWaylandServer::zmbition_published_texture_v2
{
public:
    PublishedTextureV2Private(SharedTextureManagerV2Private *man, wl_resource *resource);

    QString id;
    int32_t fd;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t offset;
    uint32_t stride;
    uint32_t modifier_hi;
    uint32_t modifier_lo;
    QList<RequestedTextureV2Private *> requesters;

    SharedTextureManagerV2Private *const manager;
    bool destroyed = false;

protected:
    void zmbition_published_texture_v2_destroy_resource(Resource *resource) override;
    void zmbition_published_texture_v2_destroy(Resource *resource) override;
};

class RequestedTextureV2Private : public QtWaylandServer::zmbition_requested_texture_v2
{
public:
    RequestedTextureV2Private(SharedTextureManagerV2Private *man, wl_resource *resource);

    SharedTextureManagerV2Private *const manager;
    bool destroyed = false;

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

SharedTextureManagerV2Private::~SharedTextureManagerV2Private()
{
    while (!idMap.isEmpty()) {
        destroyPublishedTexture(*idMap.begin());
    }
    for (const auto &requests : m_waitlist) {
        for (auto request : requests) {
            request->send_error();
            delete request;
        }
    }
    m_waitlist.clear();
}

void SharedTextureManagerV2Private::destroyPublishedTexture(PublishedTextureV2Private *pubtex)
{
    if (pubtex->destroyed) {
        return;
    }
    const auto reqs = pubtex->requesters;
    for (const auto req : reqs) {
        if (req->resource()) {
            req->send_unpublished();
        }
        destroyRequestedTexture(req);
    }
    Q_ASSERT(pubtex->requesters.isEmpty());
    idMap.remove(pubtex->id);
    pubtex->destroyed = true;
}

void SharedTextureManagerV2Private::destroyRequestedTexture(RequestedTextureV2Private *reqtex)
{
    if (reqtex->destroyed) {
        return;
    }
    QMap<QString, PublishedTextureV2Private *>::const_iterator i = idMap.constBegin();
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
    reqtex->destroyed = true;
}

void SharedTextureManagerV2Private::zmbition_shared_textures_manager_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES) << "Shared texture manager destroy";
    for (auto reqs : std::as_const(m_waitlist)) {
        for (auto it = reqs.begin(); it != reqs.end(); ) {
            if ((*it)->resource()->client() == resource->client()) {
                (*it)->send_error();
                it = reqs.erase(it);
            } else {
                ++it;
            }
        }
    }

    const auto pubs = idMap.values();
    for (auto pub : pubs) {
        if (pub->resource()->client() == resource->client()) {
            destroyPublishedTexture(pub);
        }
    }
}

static void connectRequestToPublisher(RequestedTextureV2Private* req, PublishedTextureV2Private *pub)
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

    PublishedTextureV2Private *pub = new PublishedTextureV2Private(this, handle);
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
    auto req = new RequestedTextureV2Private(this, handle);

    PublishedTextureV2Private *pub = idMap.value(id);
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
PublishedTextureV2Private::PublishedTextureV2Private(SharedTextureManagerV2Private *man, wl_resource *resource)
    : QtWaylandServer::zmbition_published_texture_v2(resource)
    , manager(man)
{
}

void PublishedTextureV2Private::zmbition_published_texture_v2_destroy_resource(Resource *resource)
{
    // called when client terminates
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture resource: " << id << " [" << resource->handle << ":]";
    manager->destroyPublishedTexture(this);
    delete this;
}

void PublishedTextureV2Private::zmbition_published_texture_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture: " << id << " [" << resource->handle << ":]";
}

// requested texture --------------------------------------------------------------------------------------------------
RequestedTextureV2Private::RequestedTextureV2Private(SharedTextureManagerV2Private *man, wl_resource *resource)
    : QtWaylandServer::zmbition_requested_texture_v2(resource)
    , manager(man)
{
}

void RequestedTextureV2Private::zmbition_requested_texture_v2_destroy_resource(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture resource [:" << resource->handle << "]";
    manager->destroyRequestedTexture(this);
    delete this;
}

void RequestedTextureV2Private::zmbition_requested_texture_v2_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture [:" << resource->handle << "]";
}
