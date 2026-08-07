#include "loader.h"
#include <dlfcn.h>
#include <dirent.h>
#include <string.h>
#include <stdio.h>

static void *game_handle = NULL;
typedef struct { char path[256]; char title[32]; } item_t;
static item_t game_items[64];
static int    game_count  = 0;
 
typedef const game_t *(*entry_fn)(void);

//find games in build/*.so and populate game_items with their paths and titles
void loader_init(void) {
    game_count = 0;
    DIR *d = opendir("build"); // games live in build/*.so
    if (!d) 
    { 
        fprintf(stderr, "loader: cannot open build/\n"); 
        return; 
    }
    
    struct dirent *e; //dirent holds file/directory information
    while ((e = readdir(d)) && game_count < 64) {
        
        //get files with .so extension
        const char *n = e->d_name;
        size_t len = strlen(n);
        if (len < 4 || strcmp(n + len - 3, ".so") != 0) continue;
        char path[256];
        snprintf(path, sizeof path, "build/%s", n);
        
        void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!h) continue;
        entry_fn entry = (entry_fn)dlsym(h, "get_game");
        if (entry) {
            const game_t *g = entry();
            if (g && g->version == ABI_VERSION && g->name) 
            {
                snprintf(game_items[game_count].path,  sizeof game_items[0].path,  "%s", path);
                snprintf(game_items[game_count].title, sizeof game_items[0].title, "%s", g->name);
                game_count++;
            }
        }
        dlclose(h);                          // close the probe; reopened on launch
    }
    closedir(d);
}

int loader_game_count(void)  { return game_count; }
const char *loader_game_title(int i) 
{ 
    return (i >= 0 && i < game_count) ? game_items[i].title : ""; 
}

const game_t *loader_open(const char *path) {
    game_handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!game_handle) 
    { 
        fprintf(stderr, "dlopen: %s\n", dlerror()); 
        return NULL; 
    }
    entry_fn entry = (entry_fn)dlsym(game_handle, "get_game");
    if (!entry) 
    { 
        fprintf(stderr, "no game_entry\n"); 
        dlclose(game_handle); 
        game_handle = NULL; return NULL; 
    }
    const game_t *g = entry();
    if (!g || g->version != ABI_VERSION) 
    {
        fprintf(stderr, "abi mismatch\n"); 
        dlclose(game_handle); 
        game_handle = NULL; 
        return NULL;
    }
    return g;
}
const game_t *loader_open_game_by_index(int i) {
    if (i < 0 || i >= game_count) 
        return NULL;
    return loader_open(game_items[i].path);
}
void loader_close(void) {
    if (game_handle) 
    { 
        dlclose(game_handle); 
        game_handle = NULL; 
    }
}