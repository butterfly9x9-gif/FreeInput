import {CardHeading} from './CardHeading';
import { useId, type ReactNode } from "react";
import { Field, FieldLabel, FieldDescription } from "@/components/ui/field";
import { Input } from "@/components/ui/input";
import { Slider } from "@/components/ui/slider";
import {
  Select,
  SelectTrigger,
  SelectValue,
  SelectContent,
  SelectGroup,
  SelectItem,
} from "@/components/ui/select";
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group";
export function Choice({
  label,
  value,
  options,
  onChange,
  help,
  disabled = false,
  unavailable = {},
}: {
  label: string;
  value: string;
  options: string[];
  onChange: (v: string) => void;
  help?: string;
  disabled?: boolean;
  unavailable?: Record<string,string>;
}) {
  const id = useId();
  return (
    <Field>
      <FieldLabel htmlFor={id}>{label}</FieldLabel>
      <Select value={value} onValueChange={onChange} disabled={disabled}>
        <SelectTrigger id={id} className="w-full">
          <SelectValue />
        </SelectTrigger>
        <SelectContent position="popper">
          <SelectGroup>
            {options.map((o) => (
                <SelectItem value={o} key={o} disabled={!!unavailable[o]} title={unavailable[o]}>
                  <span>{o}</span>{unavailable[o]&&<span className="ml-3 rounded border border-border bg-muted px-2 py-0.5 text-xs text-muted-foreground">{unavailable[o]}</span>}
              </SelectItem>
            ))}
          </SelectGroup>
        </SelectContent>
      </Select>
      {help && <FieldDescription>{help}</FieldDescription>}
    </Field>
  );
}
export function NumberField({
  label,
  value,
  min = 0,
  max = 100,
  step = 1,
  unit = "",
  onChange,
  help,
  slider = true,
}: {
  label: string;
  value: number;
  min?: number;
  max?: number;
  step?: number;
  unit?: string;
  onChange: (v: number) => void;
  help?: string;
  slider?: boolean;
}) {
  const id = useId();
  return (
    <Field>
      <div className="field-heading">
        <FieldLabel htmlFor={id}>{label}</FieldLabel>
        <span className="numeric">
          <Input
            id={id}
            aria-label={label}
            type="number"
            min={min}
            max={max}
            step={step}
            value={value}
            onChange={(e) => {
              const n = Number(e.target.value);
              if (Number.isFinite(n)) onChange(Math.min(max, Math.max(min, n)));
            }}
          />
          <span>{unit}</span>
        </span>
      </div>
      {slider&&<Slider
        aria-label={label + "滑块"}
        value={[value]}
        min={min}
        max={max}
        step={step}
        onValueChange={(v) => onChange(v[0])}
      />}
      {help && <FieldDescription>{help}</FieldDescription>}
    </Field>
  );
}
export function Segments({
  value,
  items,
  onChange,
  label,
}: {
  value: string;
  items: { value: string; label: string }[];
  onChange: (v: string) => void;
  label: string;
}) {
  return (
    <ToggleGroup
      aria-label={label}
      type="single"
      variant="outline"
      value={value}
      onValueChange={(v) => {
        if (v) onChange(v);
      }}
    >
      {items.map((i) => (
        <ToggleGroupItem key={i.value} value={i.value}>
          {i.label}
        </ToggleGroupItem>
      ))}
    </ToggleGroup>
  );
}
export function Section({
  heading = true,
  value,
  title,
  description,
  children,
  action,
}: {
  heading?: boolean;
  value?: ReactNode;
  title: string;
  description?: string;
  children: ReactNode;
  action?: ReactNode;
}) {
  return (
    <section className="panel" aria-label={title}>
      {heading?<CardHeading title={title} value={value} description={description} action={action}/>:description&&<p className="card-description">{description}</p>}
      {children}
    </section>
  );
}
