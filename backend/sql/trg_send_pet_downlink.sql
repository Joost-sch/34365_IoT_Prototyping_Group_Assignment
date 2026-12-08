-- http requests from the database
create extension if not exists pg_net with schema extensions;

-- new queue row -> ttn-downlink function
create or replace function public.send_pet_downlink()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_secret text;
begin
    begin
        
        select decrypted_secret into v_secret
          from vault.decrypted_secrets
         where name = 'downlink_secret'
         limit 1;

        if v_secret is null then
            raise warning 'send_pet_downlink: no downlink_secret in Vault, downlink_queue.id % not sent', new.id;
            return new;
        end if;

        -- send state to the edge function
        perform net.http_post(
            url     := 'https://pxtaedcjlrgxagyqvyzv.supabase.co/functions/v1/ttn-downlink',
            body    := jsonb_build_object('device_id', 'character-device', 'state', new.pet_state),
            headers := jsonb_build_object('Content-Type', 'application/json', 'x-downlink-secret', v_secret)
        );

        -- mark as sent
        update public.downlink_queue set sent = true where id = new.id;
    exception when others then
        raise warning 'send_pet_downlink failed for downlink_queue.id %: % (%)',
            new.id, sqlerrm, sqlstate;
    end;
    return new;
end;
$$;

drop trigger if exists trg_send_pet_downlink on public.downlink_queue;
create trigger trg_send_pet_downlink
    after insert on public.downlink_queue
    for each row execute function public.send_pet_downlink();
