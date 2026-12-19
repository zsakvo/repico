#include "extensions.h"
#include "app_publish.h"
#include "notebook.h"
#include <string.h>

const char *extension_run(const Manifest *m,const char *method,const cJSON *args,cJSON **value)
{
    Device *d=app_publish_device();
    if (!d) return "MEDIA_GONE";
    const cJSON *a=cJSON_GetArrayItem(args,0);
    if (!strcmp(method,"dictionary.lookup")) {
        if (!(m->permissions&SDK_DICTIONARY)) return "DENIED";
        if (!cJSON_IsString(a)) return "INVALID";
        char answer[1024];
        int err=dictionary_query(d,a->valuestring,answer,sizeof answer);
        if (err) return err==RD_END ? "NOT_FOUND" : err==RD_RANGE ? "INVALID" : "IO";
        *value=cJSON_CreateString(answer);
    } else if (!strcmp(method,"standby.apply")) {
        if (!(m->permissions&SDK_STANDBY)) return "DENIED";
        if (!cJSON_IsNumber(a) || a->valuedouble!=a->valueint || (unsigned)a->valueint>2) return "INVALID";
        if (standby_set(d,a->valueint)) return "IO";
        *value=cJSON_CreateBool(!d->lock.required);
    } else if (!strcmp(method,"reading.days")) {
        if (!(m->permissions&SDK_READING)) return "DENIED";
        int today=d->model.year && d->prefs.week>=0 && d->prefs.week<100000 ? d->prefs.week+d->model.weekday : 0;
        cJSON *o=cJSON_CreateObject();
        cJSON *days=cJSON_AddArrayToObject(o,"seconds");
        if (!days) { cJSON_Delete(o); return "LIMIT"; }
        cJSON_AddNumberToObject(o,"streak",d->model.streak_days);
        cJSON_AddNumberToObject(o,"today",today);
        for (int j=0;j<93;j++) {
            int day=today-j,i=day>0 ? day%93 : 0;
            unsigned ms=(day>0 && day==d->prefs.history[i].day) ? d->prefs.history[i].ms : 0;
            if (!cJSON_AddItemToArray(days,cJSON_CreateNumber(ms>86400000 ? 0 : ms/1000))) {
                cJSON_Delete(o); return "LIMIT";
            }
        }
        *value=o;
    } else if (!strcmp(method,"reading.excerpts")) {
        if (!(m->permissions&SDK_READING)) return "DENIED";
        if (!cJSON_IsNumber(a) || a->valuedouble!=a->valueint || (unsigned)a->valueint>19999) return "INVALID";
        Excerpt note;
        unsigned count;
        int err=notebook_read(d,a->valueint,&note,&count);
        if (err<0) return "IO";
        cJSON *o=cJSON_CreateObject();
        if (!o) return "LIMIT";
        cJSON_AddNumberToObject(o,"count",count);
        if (!err) {
            cJSON_AddStringToObject(o,"text",note.text);
            cJSON_AddStringToObject(o,"title",note.title);
            cJSON_AddNumberToObject(o,"chapter",note.chapter);
            cJSON_AddNumberToObject(o,"day",note.day);
        }
        *value=o;
    } else return "UNSUPPORTED";
    return *value ? NULL : "LIMIT";
}
