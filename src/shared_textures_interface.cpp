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
#include "qwayland-server-mbition-shared-textures-unstable-v1.h"
#include "shared_textures_interface.h"
#include "kwinsharedtextures_logging.h"

class PublishedTexturePrivate;
class RequestedTexturePrivate;

using namespace KWin;

class SharedTextureManagerPrivate : public QtWaylandServer::zmbition_shared_textures_manager_v1
{
public:
    SharedTextureManagerPrivate(SharedTextureManager *q);
    ~SharedTextureManagerPrivate();

    void destroyPublishedTexture(PublishedTexturePrivate *pubtex);
    void destroyRequestedTexture(RequestedTexturePrivate *reqtex);

    SharedTextureManager *q;
    QMap<QString, PublishedTexturePrivate *> idMap;
    QMap<QString, QList<RequestedTexturePrivate *>> m_waitlist;

protected:
    void zmbition_shared_textures_manager_v1_publish(Resource *resource, uint32_t texture, const QString &id,
                                                     uint32_t width, uint32_t height, uint32_t format, int32_t fd,
                                                     uint32_t offset, uint32_t stride) override;
    void zmbition_shared_textures_manager_v1_request(Resource *resource, uint32_t texture, const QString &id) override;
    void zmbition_shared_textures_manager_v1_destroy(Resource *resource) override;
};

class PublishedTexturePrivate : public QtWaylandServer::zmbition_published_texture_v1
{
public:
    PublishedTexturePrivate(SharedTextureManagerPrivate *man, wl_resource *resource);

    QString id;
    int32_t fd;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t offset;
    uint32_t stride;
    QList<RequestedTexturePrivate *> requesters;

    SharedTextureManagerPrivate *const manager;
    bool destroyed = false;

protected:
    void zmbition_published_texture_v1_destroy_resource(Resource *resource) override;
    void zmbition_published_texture_v1_destroy(Resource *resource) override;
};

class RequestedTexturePrivate : public QtWaylandServer::zmbition_requested_texture_v1
{
public:
    RequestedTexturePrivate(SharedTextureManagerPrivate *man, wl_resource *resource);

    SharedTextureManagerPrivate *const manager;
    bool destroyed = false;

protected:
    void zmbition_requested_texture_v1_destroy_resource(Resource *resource) override;
    void zmbition_requested_texture_v1_destroy(Resource *resource) override;
};

// texture manager ----------------------------------------------------------------------------------------------------
SharedTextureManagerPrivate::SharedTextureManagerPrivate(SharedTextureManager *q)
    : QtWaylandServer::zmbition_shared_textures_manager_v1(*waylandServer()->display(), 1)
    , q(q)
{
}

SharedTextureManagerPrivate::~SharedTextureManagerPrivate()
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

void SharedTextureManagerPrivate::destroyPublishedTexture(PublishedTexturePrivate *pubtex)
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

void SharedTextureManagerPrivate::destroyRequestedTexture(RequestedTexturePrivate *reqtex)
{
    if (reqtex->destroyed) {
        return;
    }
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
    reqtex->destroyed = true;
}

void SharedTextureManagerPrivate::zmbition_shared_textures_manager_v1_destroy(Resource *resource)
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

static void connectRequestToPublisher(RequestedTexturePrivate* req, PublishedTexturePrivate *pub)
{
    pub->requesters.append(req);
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "  -> send requested texture ready [" << pub->resource()->handle << ":" << req->resource()->handle << "]";
    req->send_ready(pub->fd, pub->width, pub->height, pub->format, pub->offset, pub->stride);
}

void SharedTextureManagerPrivate::zmbition_shared_textures_manager_v1_publish(
    Resource *resource, uint32_t texture, const QString &id, uint32_t width, uint32_t height, uint32_t format,
    int32_t fd, uint32_t offset, uint32_t stride)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Publish id: " << id << ", fd: " << fd << ", format: " << format << ", width: " << width
                       << ", height: " << height << ", offset: " << offset << ", stride: " << stride;

    wl_resource *handle = wl_resource_create(resource->client(), &zmbition_published_texture_v1_interface,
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
    pub->send_success();

    const auto reqs = m_waitlist.take(id);
    for (auto req : reqs) {
        connectRequestToPublisher(req, pub);
    }
}

void SharedTextureManagerPrivate::zmbition_shared_textures_manager_v1_request(Resource *resource, uint32_t texture,
                                                                              const QString &id)
{
    qCDebug(KWIN_SHAREDTEXTURES) << "Request id:" << id;

    wl_resource *handle = wl_resource_create(resource->client(), &zmbition_requested_texture_v1_interface, 1, texture);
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
    }
}

SharedTextureManager::SharedTextureManager()
    : KWin::Plugin()
    , d(new SharedTextureManagerPrivate(this))
{
    //qCritical() << "SharedTextureManager constructor";
}

SharedTextureManager::~SharedTextureManager()
{
}

// published texture --------------------------------------------------------------------------------------------------
PublishedTexturePrivate::PublishedTexturePrivate(SharedTextureManagerPrivate *man, wl_resource *resource)
    : QtWaylandServer::zmbition_published_texture_v1(resource)
    , manager(man)
{
}

void PublishedTexturePrivate::zmbition_published_texture_v1_destroy_resource(Resource *resource)
{
    // called when client terminates
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture resource: " << id << " [" << resource->handle << ":]";
    manager->destroyPublishedTexture(this);
    delete this;
}

void PublishedTexturePrivate::zmbition_published_texture_v1_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy published texture: " << id << " [" << resource->handle << ":]";
}

// requested texture --------------------------------------------------------------------------------------------------
RequestedTexturePrivate::RequestedTexturePrivate(SharedTextureManagerPrivate *man, wl_resource *resource)
    : QtWaylandServer::zmbition_requested_texture_v1(resource)
    , manager(man)
{
}

void RequestedTexturePrivate::zmbition_requested_texture_v1_destroy_resource(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture resource [:" << resource->handle << "]";
    manager->destroyRequestedTexture(this);
    delete this;
}

void RequestedTexturePrivate::zmbition_requested_texture_v1_destroy(Resource *resource)
{
    qCDebug(KWIN_SHAREDTEXTURES).nospace() << "Destroy requested texture [:" << resource->handle << "]";
}
