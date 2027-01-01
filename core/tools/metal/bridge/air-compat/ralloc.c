/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* The minimal ralloc util/ralloc.h declares, for linking the AIR reader
 * (tools/mesa/air) into the Metal frontend without a Mesa tree. Each
 * allocation carries a header naming its parent and its children;
 * freeing a parent frees the tree under it. One mutex guards the tree
 * links, because pipeline creation can parse modules on several threads
 * at once. Allocation failure aborts, as Mesa's ralloc does: the reader
 * has no path that checks for NULL. */
#include "util/ralloc.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct nb_ralloc {
   struct nb_ralloc *parent;
   struct nb_ralloc *first_child;
   struct nb_ralloc *next_sibling;
   size_t size;
   max_align_t align; /* the payload follows, max-aligned */
};

static pthread_mutex_t nb_ralloc_lock = PTHREAD_MUTEX_INITIALIZER;

static struct nb_ralloc *
nb_header(void *ptr)
{
   return (struct nb_ralloc *)ptr - 1;
}

static void *
nb_payload(struct nb_ralloc *h)
{
   return h + 1;
}

static void
nb_link(struct nb_ralloc *parent, struct nb_ralloc *h)
{
   h->parent = parent;
   h->next_sibling = NULL;
   if (parent) {
      h->next_sibling = parent->first_child;
      parent->first_child = h;
   }
}

static void
nb_unlink(struct nb_ralloc *h)
{
   struct nb_ralloc *parent = h->parent;
   if (!parent)
      return;
   struct nb_ralloc **at = &parent->first_child;
   while (*at && *at != h)
      at = &(*at)->next_sibling;
   if (*at)
      *at = h->next_sibling;
   h->parent = NULL;
   h->next_sibling = NULL;
}

static void
nb_free_tree(struct nb_ralloc *h)
{
   struct nb_ralloc *child = h->first_child;
   while (child) {
      struct nb_ralloc *next = child->next_sibling;
      nb_free_tree(child);
      child = next;
   }
   free(h);
}

void *
ralloc_size(const void *ctx, size_t size)
{
   struct nb_ralloc *h = malloc(sizeof(*h) + (size ? size : 1));
   if (!h)
      abort();
   h->first_child = NULL;
   h->size = size;
   pthread_mutex_lock(&nb_ralloc_lock);
   nb_link(ctx ? nb_header((void *)ctx) : NULL, h);
   pthread_mutex_unlock(&nb_ralloc_lock);
   return nb_payload(h);
}

void *
rzalloc_size(const void *ctx, size_t size)
{
   void *ptr = ralloc_size(ctx, size);
   memset(ptr, 0, size);
   return ptr;
}

void *
reralloc_size(const void *ctx, void *ptr, size_t size)
{
   if (!ptr)
      return ralloc_size(ctx, size);
   struct nb_ralloc *old = nb_header(ptr);
   pthread_mutex_lock(&nb_ralloc_lock);
   struct nb_ralloc *parent = old->parent;
   struct nb_ralloc *h = realloc(old, sizeof(*h) + (size ? size : 1));
   if (!h)
      abort();
   if (h != old) {
      /* the tree still points at the old address: move the parent's link
       * and every child's parent pointer to the new one */
      if (parent) {
         struct nb_ralloc **at = &parent->first_child;
         while (*at && *at != old)
            at = &(*at)->next_sibling;
         if (*at)
            *at = h;
      }
      for (struct nb_ralloc *child = h->first_child; child;
           child = child->next_sibling)
         child->parent = h;
   }
   h->size = size;
   pthread_mutex_unlock(&nb_ralloc_lock);
   return nb_payload(h);
}

void *
rerzalloc_size(const void *ctx, void *ptr, size_t old_size, size_t new_size)
{
   void *grown = reralloc_size(ctx, ptr, new_size);
   if (new_size > old_size)
      memset((char *)grown + old_size, 0, new_size - old_size);
   return grown;
}

void
ralloc_free(void *ptr)
{
   if (!ptr)
      return;
   struct nb_ralloc *h = nb_header(ptr);
   pthread_mutex_lock(&nb_ralloc_lock);
   nb_unlink(h);
   pthread_mutex_unlock(&nb_ralloc_lock);
   nb_free_tree(h);
}

char *
ralloc_strndup(const void *ctx, const char *str, size_t n)
{
   if (!str)
      return NULL;
   size_t len = 0;
   while (len < n && str[len])
      len++;
   char *copy = ralloc_size(ctx, len + 1);
   memcpy(copy, str, len);
   copy[len] = '\0';
   return copy;
}

char *
ralloc_strdup(const void *ctx, const char *str)
{
   return str ? ralloc_strndup(ctx, str, strlen(str)) : NULL;
}

char *
ralloc_asprintf(const void *ctx, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);
   va_list measure;
   va_copy(measure, ap);
   int len = vsnprintf(NULL, 0, fmt, measure);
   va_end(measure);
   if (len < 0)
      abort();
   char *text = ralloc_size(ctx, (size_t)len + 1);
   vsnprintf(text, (size_t)len + 1, fmt, ap);
   va_end(ap);
   return text;
}
