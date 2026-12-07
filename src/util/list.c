#include "util/list.h"
#include <stdlib.h>

list_node_t* list_add(list_t* list, void* data) {
    list_node_t* node = (list_node_t*)malloc(sizeof(list_node_t));

    if (node == NULL) {
        return node;
    }

    node->data = data;
    node->next = NULL;

    if (list->_first == NULL) {
        list->_first = node;
    }

    if (list->_last != NULL) {
        list->_last->next = node;
    }

    list->_last = node;
    return node;
}

// Unlinks and frees every node holding data (not the data itself). A caller walking the list
// (list_foreach) must stop at once after removing its current item: that node is gone.
void list_remove(list_t* list, void* data) {
    list_node_t* ptr = list->_first;
    list_node_t* prev = NULL;

    while (ptr != NULL) {
        list_node_t* next = ptr->next;
        if (ptr->data == data) {
            if (prev != NULL) {
                prev->next = next;
            } else {
                list->_first = next;
            }

            if (ptr == list->_last) {
                list->_last = prev;
            }

            free(ptr);
        } else {
            prev = ptr;
        }

        ptr = next;
    }
}
