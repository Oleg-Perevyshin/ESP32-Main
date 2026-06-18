// src/stores/DeviceStore.ts
import { writable, get } from 'svelte/store'
import type { IDevice } from './Interfaces'

interface IDeviceComplete {
  apiData: IDevice | null
  dynamicValues: Record<string, boolean | string | number | number[] | object | object[] | null>
}

const createDeviceStore = () => {
  const { subscribe, set, update } = writable<IDeviceComplete>({
    apiData: null,
    dynamicValues: {},
  })

  return {
    subscribe,
    set,
    update,
    reset: () => set({ apiData: null, dynamicValues: {} }),

    setDynamicValue: (key: string, value: boolean | string | number | number[] | object | null) =>
      update((store) => ({ ...store, dynamicValues: { ...store.dynamicValues, [key]: value } })),

    removeDynamicValue: (key: string) =>
      update((store) => ({ ...store, dynamicValues: Object.fromEntries(Object.entries(store.dynamicValues).filter(([k]) => k !== key)) })),

    getDynamicValue: (key: string) => {
      const store = get({ subscribe })
      return store.dynamicValues[key] ?? null
    },

    getApiData: () => {
      const store = get({ subscribe })
      return store.apiData ?? null
    },
  }
}

export const DeviceStore = createDeviceStore()
