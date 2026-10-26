/**
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * This file is part of osm2pgsql (https://osm2pgsql.org/).
 *
 * Copyright (C) 2006-2026 by the osm2pgsql developer community.
 * For a full list of authors see the git log.
 */

#include "middle-coda.hpp"

#include "idlist.hpp"
#include "node-persistent-cache.hpp"
#include "options.hpp"
#include "util.hpp"

#include <osmium/coda/database.hpp>

middle_query_coda_t::middle_query_coda_t(
    std::shared_ptr<osmium::coda::Database> database,
    std::shared_ptr<node_persistent_cache_t> persistent_cache,
    middle_coda_options const &options)
: m_database(std::move(database)),
  m_persistent_cache(std::move(persistent_cache)), m_store_options(options)
{
}

osmium::Location middle_query_coda_t::get_node_location(osmid_t id)
{
    if (m_persistent_cache) {
        return m_persistent_cache->get(id);
    }
    return m_database->get_location(id);
}

size_t middle_query_coda_t::nodes_get_list(osmium::WayNodeList *nodes)
{
    assert(nodes);

    std::size_t count = 0;

    for (auto &n : *nodes) {
        auto const loc = get_node_location(n.ref());
        n.set_location(loc);
        if (loc.valid()) {
            ++count;
        }
    }

    return count;
}

bool middle_query_coda_t::node_get(osmid_t id, osmium::memory::Buffer *buffer)
{
    assert(buffer);

    if (m_store_options.nodes) {
        auto *const node = m_database->get_node(*buffer, id);
        if (node) {
            return true;
        }
    }

    if (m_store_options.use_flat_node_file) {
        auto const location = m_persistent_cache->get(id);
        if (!location.valid()) {
            return false;
        }

        {
            osmium::builder::NodeBuilder builder{*buffer};
            builder.set_id(id);
            builder.set_location(location);
        }

        buffer->commit();
        return true;
    }

    return false;
}

bool middle_query_coda_t::way_get(osmid_t id, osmium::memory::Buffer *buffer)
{
    assert(buffer);

    return m_database->get_way(*buffer, id);
}

std::size_t
middle_query_coda_t::rel_members_get(osmium::Relation const &rel,
                                     osmium::memory::Buffer *buffer,
                                     osmium::osm_entity_bits::type types)
{
    assert(buffer);

    std::size_t members_found = 0;

    for (auto const &member : rel.members()) {
        if (member.type() == osmium::item_type::node &&
            (types & osmium::osm_entity_bits::node)) {
            if (m_database->get_node(*buffer, member.ref())) {
                ++members_found;
            }
        } else if (member.type() == osmium::item_type::way &&
                   (types & osmium::osm_entity_bits::way)) {
            if (m_database->get_way(*buffer, member.ref())) {
                ++members_found;
            }
        }
    }

    return members_found;
}

bool middle_query_coda_t::relation_get(osmid_t id,
                                       osmium::memory::Buffer *buffer)
{
    assert(buffer);

    return m_database->get_relation(*buffer, id);
}

middle_coda_t::middle_coda_t(std::shared_ptr<thread_pool_t> thread_pool,
                             options_t const *options)
: middle_t(std::move(thread_pool)),
  m_store_options(build_store_options(*options)),
  m_database_config(build_database_config(m_store_options, *options)),
  m_database(std::make_shared<osmium::coda::Database>(
      options->middle_coda_database, m_database_config)),
  m_options(options)
{
    if (m_store_options.use_flat_node_file) {
        m_persistent_cache = std::make_shared<node_persistent_cache_t>(
            options->flat_node_file, !options->append, options->droptemp);
    }
}

middle_coda_options middle_coda_t::build_store_options(options_t const &options)
{
    middle_coda_options coda_options;

    coda_options.with_attributes = options.extra_attributes;
    coda_options.nodes = true; // Currently this is always needed for two-stage processing to work
    coda_options.use_flat_node_file = !options.flat_node_file.empty();

    if (options.extra_attributes) {
        throw std::runtime_error{
            "Middle 'coda' currently doesn't support extra attributes."};
    }

    return coda_options;
}

osmium::coda::DatabaseConfig
middle_coda_t::build_database_config(middle_coda_options const &coda_options,
                                     options_t const &options)
{
    osmium::coda::DatabaseConfig config;

    config.mode = options.append ? osmium::coda::database_mode::update
                                 : osmium::coda::database_mode::create;
    config.with_indexes = !options.droptemp;
    config.with_nodes = coda_options.nodes;
    config.with_locations = !coda_options.use_flat_node_file;

    return config;
}

void middle_coda_t::start()
{
    log_debug("Middle 'coda': Using database '{}'.",
              m_database->directory().string());
    m_database->open();
}

namespace {

template <typename T>
void log_stats(T const &store, char const *name)
{
    double hit_ratio = 0;

    if (store.cache_misses() > 0) {
        hit_ratio =
            store.cache_hits() /
            static_cast<double>(store.cache_hits() + store.cache_misses());
    }

    log_debug("Middle 'coda': db '{}': cache size={}k capacity={}k "
              "generations={} hits={}k misses={}k ({}% hits)",
              name, store.cache_size() / 1024, store.max_cache_size() / 1024,
              store.cache_generations(), store.cache_hits() / 1024,
              store.cache_misses() / 1024, std::round(hit_ratio * 100));
}

} // anonymous namespace

void middle_coda_t::stop()
{
    if (!m_store_options.use_flat_node_file) {
        log_stats(m_database->location_store(), "location");
    }

    if (m_options->append) {
        log_stats(m_database->n2w_store(), "n2w");
        log_stats(m_database->n2r_store(), "n2r");
        log_stats(m_database->w2r_store(), "w2r");
        log_stats(m_database->r2r_store(), "r2r");
    }

    log_debug("Middle 'coda': Close database.");
    m_database->close();

    if (m_options->droptemp) {
        log_debug("Middle 'coda': Removing database...");
        m_database->remove();
        log_debug("Middle 'coda': Removing database done.");
    }
}

void middle_coda_t::wait() {}

void middle_coda_t::node(osmium::Node const &node)
{
    if (m_persistent_cache) {
        m_persistent_cache->set(node.id(), node.location());
    }

    if (m_options->append) {
        m_database->update_node(node);
    } else {
        m_database->add_node(node);
    }
}

void middle_coda_t::way(osmium::Way const &way)
{
    if (m_options->append) {
        m_database->update_way(way);
    } else {
        m_database->add_way(way);
    }
}

void middle_coda_t::relation(osmium::Relation const &rel)
{
    if (m_options->append) {
        m_database->update_relation(rel);
    } else {
        m_database->add_relation(rel);
    }
}

void middle_coda_t::after_nodes() {
    m_database->after_nodes();
}

void middle_coda_t::after_ways()
{
    if (m_options->append) {
        return;
    }

    log_debug("Middle 'coda': Building nodes-to-ways index...");

    util::timer_t timer;
    auto const count = m_database->build_way_index();
    timer.stop();
    auto const elapsed_sec =
        std::chrono::duration_cast<std::chrono::seconds>(timer.elapsed());

    log_debug("Middle 'coda': Built nodes-to-ways index with {} entries in {}.",
              count, elapsed_sec);
}

void middle_coda_t::after_relations()
{
    if (m_options->append) {
        return;
    }

    log_debug("Middle 'coda': Building objects-to-relations indexes...");

    util::timer_t timer;
    auto const counts = m_database->build_relation_indexes();
    timer.stop();
    auto const elapsed_sec =
        std::chrono::duration_cast<std::chrono::seconds>(timer.elapsed());

    log_debug("Middle 'coda': Built objects-to-relations indexes with "
              "{}/{}/{} entries in {}.",
              counts.nodes(), counts.ways(), counts.relations(), elapsed_sec);
}

void middle_coda_t::get_node_parents(idlist_t const &changed_nodes,
                                     idlist_t *parent_ways,
                                     idlist_t *parent_relations)
{
    assert(parent_relations);

    for (auto const id : changed_nodes) {
        if (parent_ways) {
            m_database->get_n2w(id, [&](osmium::unsigned_object_id_type ref) {
                parent_ways->push_back(static_cast<osmium::object_id_type>(ref));
            });
        }
        m_database->get_n2r(id, [&](osmium::unsigned_object_id_type ref) {
            parent_relations->push_back(
                static_cast<osmium::object_id_type>(ref));
        });
    }
}

void middle_coda_t::get_way_parents(idlist_t const &changed_ways,
                                    idlist_t *parent_relations)
{
    assert(parent_relations);

    for (auto const id : changed_ways) {
        m_database->get_w2r(id, [&](osmium::unsigned_object_id_type ref) {
            parent_relations->push_back(
                static_cast<osmium::object_id_type>(ref));
        });
    }
}

std::shared_ptr<middle_query_t> middle_coda_t::get_query_instance()
{
    auto mid = std::make_unique<middle_query_coda_t>(
        m_database, m_persistent_cache, m_store_options);

    return std::shared_ptr<middle_query_t>(mid.release());
}

void middle_coda_t::set_requirements(
    output_requirements const & /*requirements*/)
{
    log_debug("Middle 'coda' options:");
    log_debug("  nodes: {}", m_store_options.nodes);
    log_debug("  untagged_nodes: {}", m_store_options.untagged_nodes);
    log_debug("  use_flat_node_file: {}", m_store_options.use_flat_node_file);
    log_debug("  with_attributes: {}", m_store_options.with_attributes);
}
