#ifndef OSM2PGSQL_MIDDLE_CODA_HPP
#define OSM2PGSQL_MIDDLE_CODA_HPP

/**
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * This file is part of osm2pgsql (https://osm2pgsql.org/).
 *
 * Copyright (C) 2006-2026 by the osm2pgsql developer community.
 * For a full list of authors see the git log.
 */

#include <osmium/coda/database.hpp>

#include "middle.hpp"
#include "options.hpp"

class node_persistent_cache_t;

struct middle_coda_options
{
    // Store nodes in database.
    bool nodes = false;

    // Store untagged nodes also (set in addition to nodes=true).
    bool untagged_nodes = false; // XXX doesn't work yet

    // Use a flat node file
    bool use_flat_node_file = false;

    // Store attributes (timestamp, version, changeset id, user id, user name)
    bool with_attributes = false; // XXX doesn't work yet
};

class middle_query_coda_t : public middle_query_t
{
public:
    middle_query_coda_t(
        std::shared_ptr<osmium::coda::Database> database,
        std::shared_ptr<node_persistent_cache_t> persistent_cache,
        middle_coda_options const &options);

    osmium::Location get_node_location(osmid_t id) override;

    size_t nodes_get_list(osmium::WayNodeList *nodes) override;

    bool node_get(osmid_t id, osmium::memory::Buffer *buffer) override;

    bool way_get(osmid_t id, osmium::memory::Buffer *buffer) override;

    size_t rel_members_get(osmium::Relation const &rel,
                           osmium::memory::Buffer *buffer,
                           osmium::osm_entity_bits::type types) override;

    bool relation_get(osmid_t id, osmium::memory::Buffer *buffer) override;

private:
    std::shared_ptr<osmium::coda::Database> m_database;
    std::shared_ptr<node_persistent_cache_t> m_persistent_cache;

    middle_coda_options m_store_options;
}; // class middle_query_coda_t

struct middle_coda_t : public middle_t
{
    middle_coda_t(std::shared_ptr<thread_pool_t> thread_pool,
                  options_t const *options);

    void start() override;
    void stop() override;

    void wait() override;

    void node(osmium::Node const &node) override;
    void way(osmium::Way const &way) override;
    void relation(osmium::Relation const &rel) override;

    void after_nodes() override;
    void after_ways() override;
    void after_relations() override;

    void get_node_parents(idlist_t const &changed_nodes, idlist_t *parent_ways,
                          idlist_t *parent_relations) override;

    void get_way_parents(idlist_t const &changed_ways,
                         idlist_t *parent_relations) override;

    std::shared_ptr<middle_query_t> get_query_instance() override;

    void set_requirements(output_requirements const &requirements) override;

private:
    static middle_coda_options build_store_options(options_t const &options);

    static osmium::coda::DatabaseConfig
    build_database_config(middle_coda_options const &coda_options,
                          options_t const &options);

    /// Options for this middle.
    middle_coda_options m_store_options;

    osmium::coda::DatabaseConfig m_database_config;

    std::shared_ptr<osmium::coda::Database> m_database;
    std::shared_ptr<node_persistent_cache_t> m_persistent_cache;

    options_t const *m_options;

}; // class middle_coda_t

#endif // OSM2PGSQL_MIDDLE_CODA_HPP
